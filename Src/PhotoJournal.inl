// Included in PhotoMonitor.cpp. The active file keeps the version 1 JSON format.
constexpr size_t JournalByteLimit=8*1024*1024,JournalItemLimit=20000;
constexpr std::string_view JournalPrefix=R"({"version":1,"items":[)",JournalSuffix="]}";
using PendingPhotos=std::map<std::wstring,Pending>;

struct JournalFailure : std::runtime_error {using std::runtime_error::runtime_error;};
struct JournalState {std::string bytes;std::wstring revision;};

bool JournalTerminal(const Pending& row){
    return row.item.state==L"完了"||row.item.state==L"対象外";
}

fs::path JournalSibling(const fs::path& active,const wchar_t* name){return active.parent_path()/name;}

struct JournalHandle {
    HANDLE value=INVALID_HANDLE_VALUE;
    void Close(){if(value!=INVALID_HANDLE_VALUE){CloseHandle(value);value=INVALID_HANDLE_VALUE;}}
    ~JournalHandle(){Close();}
};

void CheckJournalPath(const fs::path& path){
    DWORD attributes=GetFileAttributesW(path.c_str());
    if(attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))
        throw JournalFailure("Journal path is a folder or a redirected file");
}


fs::path JournalDataDirectory(const fs::path& base){
    auto directory=base/L"Data";
    fs::create_directories(directory);
    auto attributes=GetFileAttributesW(directory.c_str());
    if(attributes==INVALID_FILE_ATTRIBUTES||(attributes&FILE_ATTRIBUTE_REPARSE_POINT))
        throw JournalFailure("Journal Data directory is missing or redirected");
    return directory;
}

fs::path JournalLocation(const fs::path& base){
    auto current=JournalDataDirectory(base);
    const wchar_t* files[]{L"stage3-journal.json",L"stage3-journal-archive.sqlite",L"stage3-journal-recovery.json"};
    auto present=[&](const fs::path& directory){
        bool found=false;
        for(auto name:files)found=fs::exists(directory/name)||found;
        return found;
    };
    // Keep legacy files together. General data migration parses a complete JSON file
    // and could move the active file away from its archive after compaction.
    bool legacy=present(base);
    if(legacy&&present(current))throw JournalFailure("Both legacy and Data journals exist; resolve the conflict before restarting");
    return (legacy?base:current)/files[0];
}
struct JournalArchive {
    sqlite3* db=nullptr;
    fs::path path;
    bool writing=false;
    explicit JournalArchive(const fs::path& active):path(JournalSibling(active,L"stage3-journal-archive.sqlite")){}
    ~JournalArchive(){if(db)sqlite3_close(db);}
    void Check(int code){
        if(code!=SQLITE_OK&&code!=SQLITE_DONE&&code!=SQLITE_ROW)
            throw JournalFailure(std::string("Journal archive: ")+sqlite3_errmsg(db));
    }
    void Sql(const char* sql){Check(sqlite3_exec(db,sql,nullptr,nullptr,nullptr));}
    struct Statement {
        JournalArchive& archive;
        sqlite3_stmt* query=nullptr;
        Statement(JournalArchive& owner,const char* sql):archive(owner){
            archive.Check(sqlite3_prepare_v2(archive.db,sql,-1,&query,nullptr));
        }
        ~Statement(){sqlite3_finalize(query);}
        void Text(int index,const std::string& value){
            archive.Check(sqlite3_bind_text(query,index,value.data(),int(value.size()),SQLITE_TRANSIENT));
        }
        int Step(){int code=sqlite3_step(query);archive.Check(code);return code;}
    };
    void Open(){
        if(db)return;
        CheckJournalPath(path);
        bool existing=fs::exists(path);
        Check(sqlite3_open16(path.c_str(),&db));
        sqlite3_busy_timeout(db,1000);
        Sql("PRAGMA synchronous=FULL; PRAGMA temp_store=FILE");
        if(!existing)Sql("BEGIN IMMEDIATE; CREATE TABLE completed(path TEXT NOT NULL, record TEXT NOT NULL, PRIMARY KEY(path,record)) WITHOUT ROWID; PRAGMA application_id=1263553098; COMMIT");
        Statement marker(*this,"PRAGMA application_id");
        if(marker.Step()!=SQLITE_ROW||sqlite3_column_int(marker.query,0)!=1263553098)
            throw JournalFailure("Journal archive ownership marker is invalid");
        Statement schema(*this,"SELECT record FROM completed WHERE path=? LIMIT 1");
    }
    static std::string Key(std::wstring path){
        CharLowerBuffW(path.data(),DWORD(path.size()));
        return winrt::to_string(path);
    }
    bool Contains(const std::wstring& pathToCheck){
        if(!db&&!fs::exists(path))return false;
        Open();
        Statement query(*this,"SELECT 1 FROM completed WHERE path=? LIMIT 1");
        query.Text(1,Key(pathToCheck));
        return query.Step()==SQLITE_ROW;
    }
    void Add(const std::wstring& source,const std::string& record){
        Open();
        if(!writing){Sql("BEGIN IMMEDIATE");writing=true;}
        Statement insert(*this,"INSERT OR IGNORE INTO completed(path,record) VALUES(?,?)");
        insert.Text(1,Key(source));insert.Text(2,record);insert.Step();
        Statement verify(*this,"SELECT 1 FROM completed WHERE path=? AND record=?");
        verify.Text(1,Key(source));verify.Text(2,record);
        if(verify.Step()!=SQLITE_ROW)throw JournalFailure("Journal archive verification failed");
    }
    void Commit(){if(writing){Sql("COMMIT");writing=false;}}
};

struct JournalWindow {
    struct Entry {Pending pending;std::string bytes;};
    std::map<std::wstring,Entry> entries;
    // Oldest detection time first. At equal timestamps, keep the lexically later path.
    std::set<std::pair<Time,std::wstring>> terminal;
    size_t size=JournalPrefix.size()+JournalSuffix.size();
    JournalArchive& archive;
    std::function<void()> beforeArchive;

    explicit JournalWindow(JournalArchive& store):archive(store){}

    void Add(Pending pending,std::string bytes){
        auto path=pending.item.path;
        if(path.empty())throw JournalFailure("Journal item path is empty");
        bool complete=JournalTerminal(pending);
        auto [entry,inserted]=entries.emplace(path,Entry{std::move(pending),std::move(bytes)});
        if(!inserted)throw JournalFailure("Duplicate image path in journal");
        if(entries.size()>1)++size;
        size+=entry->second.bytes.size();
        if(complete)terminal.emplace(entry->second.pending.detected,path);
        while(size>JournalByteLimit||entries.size()>JournalItemLimit){
            if(terminal.empty())throw JournalFailure("Unfinished journal entries exceed 8 MiB or 20000 items");
            auto oldest=terminal.begin();
            auto remove=entries.find(oldest->second);
            if(beforeArchive)beforeArchive();
            archive.Add(remove->first,remove->second.bytes);
            size-=remove->second.bytes.size()+(entries.size()>1?1:0);
            entries.erase(remove);terminal.erase(oldest);
        }
    }
    std::string Bytes()const{
        std::string bytes;bytes.reserve(size);bytes+=JournalPrefix;
        bool first=true;
        for(const auto& [path,entry]:entries){
            if(!first)bytes+=',';
            first=false;bytes+=entry.bytes;
        }
        bytes+=JournalSuffix;
        return bytes;
    }
};

char JournalNext(std::istream& file){
    while(file.peek()==' '||file.peek()=='\t'||file.peek()=='\n'||file.peek()=='\r')file.get();
    return char(file.peek());
}
void JournalExpect(std::istream& file,char expected){
    if(JournalNext(file)!=expected||file.get()!=expected)throw JournalFailure("Unexpected JSON syntax in journal");
}
std::string JournalToken(std::istream& file,bool object,size_t limit){
    JournalExpect(file,object?'{':'"');
    std::string value(1,object?'{':'"');
    bool quoted=!object,escape=false;
    unsigned depth=object?1:0;
    while(value.size()<limit){
        int next=file.get();
        if(next==EOF)throw JournalFailure("Truncated journal JSON");
        char ch=char(next);value+=ch;
        if(quoted){
            if(escape)escape=false;
            else if(ch=='\\')escape=true;
            else if(ch=='"'){quoted=false;if(!object)return value;}
        }else if(ch=='"')quoted=true;
        else if(ch=='{')++depth;
        else if(ch=='}'&&!--depth)return value;
    }
    throw JournalFailure("A single journal JSON item exceeds the recovery limit");
}
void ReadJournal(const fs::path& path,const std::function<void(std::string)>& accept){
    CheckJournalPath(path);
    std::ifstream file(path,std::ios::binary);
    if(!file)throw JournalFailure("Cannot open journal for reading");
    JournalExpect(file,'{');
    bool version=false,itemsFound=false;
    for(;;){
        std::string key=JournalToken(file,false,64);
        JournalExpect(file,':');
        if(key==R"("version")"&&!version){
            JournalNext(file);
            std::string number;
            while(file.peek()!=EOF&&std::string_view("0123456789.eE+-").find(char(file.peek()))!=std::string_view::npos){
                if(number.size()==64)throw JournalFailure("Invalid journal version");
                number+=char(file.get());
            }
            if(JsonValue::Parse(winrt::to_hstring(number)).GetNumber()!=1)
                throw JournalFailure("Unsupported journal version");
            version=true;
        }
        else if(key==R"("items")"&&!itemsFound){
            JournalExpect(file,'[');
            if(JournalNext(file)!=']'){
                for(;;){
                    // Parse individual rows, including oversized legacy journals, with bounded memory.
                    accept(JournalToken(file,true,16*1024*1024));
                    if(JournalNext(file)!=',')break;
                    JournalExpect(file,',');
                }
            }
            JournalExpect(file,']');itemsFound=true;
        }else throw JournalFailure("Unsupported or duplicate journal field");
        if(JournalNext(file)!=',')break;
        JournalExpect(file,',');
    }
    JournalExpect(file,'}');
    JournalNext(file);
    if(!version||!itemsFound||!file.eof()||file.bad())throw JournalFailure("Invalid journal version, fields or trailing data");
}

void PreserveJournal(const fs::path& recovery,const PendingPhotos& pending){
    auto temporary=recovery;temporary+=L".tmp";
    CheckJournalPath(recovery);CheckJournalPath(temporary);
    {
        std::ofstream file(temporary,std::ios::binary|std::ios::trunc);
        file<<JournalPrefix;
        bool first=true;
        for(const auto& [path,row]:pending){
            if(!first)file<<',';
            first=false;file<<EncodeJournalRow(row);
        }
        file<<JournalSuffix;file.close();
        if(!file)throw JournalFailure("Cannot write journal recovery snapshot");
    }
    JournalHandle handle;
    handle.value=CreateFileW(temporary.c_str(),GENERIC_WRITE,FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
    if(handle.value==INVALID_HANDLE_VALUE||!FlushFileBuffers(handle.value))
        throw JournalFailure("Cannot flush journal recovery snapshot");
    handle.Close();
    if(!MoveFileExW(temporary.c_str(),recovery.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        throw JournalFailure("Cannot publish journal recovery snapshot");
}

void Journal(PendingPhotos& pending,JournalState* previous=nullptr,bool force=false){
    auto active=Data(L"stage3-journal.json");
    auto recovery=JournalSibling(active,L"stage3-journal-recovery.json");
    JournalArchive archive(active);
    JournalWindow window(archive);
    bool preserved=false;
    // Keep the complete incoming state until both the archive and active file are durable.
    auto preserve=[&]{if(!preserved){PreserveJournal(recovery,pending);preserved=true;}};
    window.beforeArchive=preserve;
    try{
        for(auto& [path,row]:pending)window.Add(row,EncodeJournalRow(row));
    }catch(const std::exception& error){
        preserve();
        throw JournalFailure(std::string(error.what())+". Recovery snapshot retained; free space or resolve pending records before restarting");
    }
    auto bytes=window.Bytes();
    if(previous&&!force&&!preserved&&previous->bytes==bytes){
        try{if(previous->revision==ThumbnailCache::Key(active.wstring()))return;}catch(...){}
    }
    try{
        archive.Commit();
        CheckJournalPath(active);CheckJournalPath(fs::path(active.wstring()+L".tmp"));
        AtomicBytes(active,bytes);
        if(preserved&&!fs::remove(recovery))throw JournalFailure("Cannot clear journal recovery snapshot");
    }catch(...){
        preserve();
        throw JournalFailure("Cannot commit journal archive or active file; check storage access and free space before restarting");
    }
    for(auto it=pending.begin();it!=pending.end();){
        if(window.entries.count(it->first))++it;
        else it=pending.erase(it);
    }
    if(previous){previous->bytes=std::move(bytes);previous->revision=ThumbnailCache::Key(active.wstring());}
}

PendingPhotos Restore(){
    auto active=Data(L"stage3-journal.json");
    auto recovery=JournalSibling(active,L"stage3-journal-recovery.json");
    bool hasRecovery=fs::exists(recovery);
    const auto& source=hasRecovery?recovery:active;
    if(!fs::exists(source))return {};
    JournalArchive archive(active);
    JournalWindow window(archive);
    size_t rows=0;
    bool tracking=false;
    auto track=[&](const std::wstring& path){
        JournalArchive::Statement insert(archive,"INSERT INTO temp.source_paths(path) VALUES(?)");
        insert.Text(1,winrt::to_string(path));
        insert.Step();
    };
    window.beforeArchive=[&]{
        if(tracking)return;
        archive.Open();
        archive.Sql("CREATE TEMP TABLE source_paths(path TEXT PRIMARY KEY) WITHOUT ROWID");
        for(const auto& [path,entry]:window.entries)track(path);
        tracking=true;
    };
    try{
        ReadJournal(source,[&](std::string bytes){
            ++rows;
            auto row=DecodeJournalRow(bytes);
            if(tracking)track(row.item.path);
            window.Add(std::move(row),std::move(bytes));
        });
        if(hasRecovery||rows!=window.entries.size()||fs::file_size(source)>JournalByteLimit){
            archive.Commit();
            CheckJournalPath(active);CheckJournalPath(fs::path(active.wstring()+L".tmp"));
            AtomicBytes(active,window.Bytes());
            if(hasRecovery&&!fs::remove(recovery))throw JournalFailure("Cannot clear journal recovery snapshot");
        }
    }catch(const std::exception& error){
        throw JournalFailure(std::string("Cannot restore journal; source retained. ")+error.what());
    }catch(const winrt::hresult_error& error){
        throw JournalFailure("Cannot restore journal; source retained. "+winrt::to_string(error.message()));
    }
    PendingPhotos result;
    for(auto& [path,entry]:window.entries)result.emplace(path,std::move(entry.pending));
    return result;
}
