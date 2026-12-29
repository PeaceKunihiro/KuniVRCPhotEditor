namespace {
constexpr auto EntryIndexName=L"entries.idx";
constexpr auto EntryIndexTemp=L"entries.idx.tmp";
constexpr auto EntryIndexLock=L"entries.idx.lock";
constexpr size_t MaxIndexBytes=16*1024*1024;
constexpr size_t MaxIndexEntries=200000;
constexpr uint32_t EntryIndexMagic=0x4945504b; // KPEI
constexpr uint32_t EntryIndexVersion=1;
constexpr size_t FolderIndexReserve=2*1024*1024;

struct IndexHandle {
    HANDLE value;
    ~IndexHandle(){if(value!=INVALID_HANDLE_VALUE)CloseHandle(value);}
    IndexHandle(const IndexHandle&)=delete;
    IndexHandle& operator=(const IndexHandle&)=delete;
    explicit IndexHandle(HANDLE handle):value(handle){}
};
bool PlainIndexFile(HANDLE handle,bool singleLink=true){
    BY_HANDLE_FILE_INFORMATION info{};
    return handle!=INVALID_HANDLE_VALUE&&GetFileInformationByHandle(handle,&info)&&
        !(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))&&(!singleLink||info.nNumberOfLinks==1);
}
size_t IndexFileBytes(const fs::path& path){
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data)||
        data.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)||data.nFileSizeHigh||
        data.nFileSizeLow>MaxIndexBytes)return 0;
    return data.nFileSizeLow;
}
fs::file_time_type FileStamp(FILETIME stamp){
    // MSVC's filesystem clock and Win32 last-write times both use FILETIME ticks.
    return fs::file_time_type{fs::file_time_type::duration{
        static_cast<int64_t>((uint64_t(stamp.dwHighDateTime)<<32)|stamp.dwLowDateTime)}};
}
template<class T> void IndexAppend(std::string& bytes,const T& value){
    bytes.append(reinterpret_cast<const char*>(&value),sizeof(T));
}
class IndexReader {
    std::string_view bytes;
public:
    explicit IndexReader(std::string_view value):bytes(value){}
    bool Read(void* value,size_t size){
        if(size>bytes.size())return false;
        memcpy(value,bytes.data(),size);
        bytes.remove_prefix(size);
        return true;
    }
    template<class T> bool Read(T& value){return Read(&value,sizeof(T));}
    bool Empty() const {return bytes.empty();}
};
}

void DiskThumbnailCache::Describe(Entry& entry){
    const auto end=entry.key.find(L'|');
    if(end==entry.key.npos){entry.known=false;return;}
    const auto next=entry.key.find(L'|',end+1);
    if(next==entry.key.npos){entry.known=false;return;}
    const auto source=entry.key.substr(0,end);
    entry.folder=Folder(fs::path(source).parent_path().wstring());
    entry.sourceName=ThumbnailSourceName(source);
    try{
        size_t length=0;
        auto size=entry.key.substr(end+1,next-end-1);
        entry.sourceSize=std::stoull(size,&length);
        if(length!=size.size())entry.known=false;
    }catch(const std::invalid_argument&){entry.known=false;}
    catch(const std::out_of_range&){entry.known=false;}
}

std::optional<std::map<std::wstring,DiskThumbnailCache::Entry>> DiskThumbnailCache::LoadEntryIndex(
    const fs::path& path,uint64_t ticket,size_t& storedBytes){
    auto index=path/EntryIndexName;
    storedBytes=IndexFileBytes(index)+IndexFileBytes(path/EntryIndexTemp);
    IndexHandle input(CreateFileW(index.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
    LARGE_INTEGER length{};
    constexpr size_t digestBytes=SourceDigest{}.size();
    if(!PlainIndexFile(input.value)||!GetFileSizeEx(input.value,&length)||
        length.QuadPart<3*sizeof(uint32_t)+digestBytes||length.QuadPart>MaxIndexBytes)return {};
    std::string bytes(static_cast<size_t>(length.QuadPart),'\0');
    for(size_t offset=0;offset<bytes.size();){
        if(!Current(ticket))return {};
        const auto chunk=DWORD(std::min<size_t>(bytes.size()-offset,1024*1024));
        DWORD read=0;
        if(!ReadFile(input.value,bytes.data()+offset,chunk,&read,nullptr)||read!=chunk)return {};
        offset+=read;
    }
    const auto payload=bytes.size()-digestBytes;
    const auto digest=Hash(bytes.data(),payload);
    if(memcmp(digest.data(),bytes.data()+payload,digest.size())!=0)return {};
    IndexReader reader(std::string_view(bytes.data(),payload));
    uint32_t magic=0,version=0,count=0;
    constexpr size_t minRowBytes=72*sizeof(wchar_t)+2*sizeof(uint64_t)+sizeof(uint32_t)+sizeof(uint8_t);
    if(!reader.Read(magic)||!reader.Read(version)||!reader.Read(count)||
        magic!=EntryIndexMagic||version!=EntryIndexVersion||count>MaxIndexEntries||
        count>(payload-3*sizeof(uint32_t))/minRowBytes)return {};
    std::map<std::wstring,Entry> indexEntries;
    for(uint32_t i=0;i<count;++i){
        if(i%32==0&&!Current(ticket))return {};
        std::wstring name(72,L'\0');
        uint64_t bytesOnDisk=0;
        int64_t stamp=0;
        uint32_t chars=0;
        uint8_t known=0;
        if(!reader.Read(name.data(),name.size()*sizeof(wchar_t))||!OwnedName(name)||
            !reader.Read(bytesOnDisk)||bytesOnDisk>SIZE_MAX||!reader.Read(stamp)||stamp<0||
            !reader.Read(chars)||chars>32768||!reader.Read(known)||known>1||(!chars&&known))return {};
        Entry value{size_t(bytesOnDisk),fs::file_time_type{fs::file_time_type::duration{stamp}},{}};
        value.key.resize(chars);
        if(!reader.Read(value.key.data(),chars*sizeof(wchar_t))||value.key.find(L'\0')!=value.key.npos||
            (known&&!reader.Read(value.sourceDigest)))return {};
        value.known=known!=0;
        Describe(value);
        // Binary metadata is advisory. The cache read still validates the stored key and pixels.
        if(!indexEntries.emplace(std::move(name),std::move(value)).second)return {};
    }
    if(!reader.Empty())return {};
    return indexEntries;
}

void DiskThumbnailCache::SaveEntryIndex(const fs::path& path,const Config& c,uint64_t ticket,bool shutdown){
    // Called by the maintenance worker or after that worker has joined. Pixel/cache locks are
    // released during serialization I/O. The revision prevents publishing a mixed snapshot.
    size_t reservation=0;
    bool ownsTemp=false;
    IndexHandle owner(INVALID_HANDLE_VALUE);
    fs::path temporary;
    auto active=[&]{return epoch==ticket&&stopping==shutdown&&!erase&&root==path;};
    try{
        std::string data;
        uint64_t revision=0;
        uint32_t count=0;
        {
            std::lock_guard<std::mutex> guard(io);
            std::lock_guard<std::mutex> state(control);
            if(!active()||loadedRoot!=path||loadedEpoch==UINT64_MAX||!indexDirty||
                entries.size()>MaxIndexEntries)return;
            revision=indexRevision;
            count=static_cast<uint32_t>(entries.size());
        }
        IndexAppend(data,EntryIndexMagic);IndexAppend(data,EntryIndexVersion);IndexAppend(data,count);
        std::wstring last;
        for(uint32_t row=0;row<count;){
            std::lock_guard<std::mutex> guard(io);
            std::lock_guard<std::mutex> state(control);
            if(!active()||indexRevision!=revision)return;
            auto it=row?entries.upper_bound(last):entries.begin();
            for(uint32_t end=std::min(row+32,count);row<end;++row,++it){
                const auto& [name,entry]=*it;
                data.append(reinterpret_cast<const char*>(name.data()),name.size()*sizeof(wchar_t));
                IndexAppend(data,uint64_t(entry.bytes));IndexAppend(data,int64_t(entry.diskStamp.time_since_epoch().count()));
                IndexAppend(data,uint32_t(entry.key.size()));IndexAppend(data,uint8_t(entry.known));
                data.append(reinterpret_cast<const char*>(entry.key.data()),entry.key.size()*sizeof(wchar_t));
                if(entry.known)IndexAppend(data,entry.sourceDigest);
                if(data.size()>MaxIndexBytes-SourceDigest{}.size())return;
                last=name;
            }
        }
        auto digest=Hash(data.data(),data.size());IndexAppend(data,digest);
        if(!Safe(path.parent_path())||!Safe(path))return;
        owner.value=CreateFileW((path/EntryIndexLock).c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,
            OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(!PlainIndexFile(owner.value))return;
        auto destination=path/EntryIndexName;
        temporary=path/EntryIndexTemp;
        auto removeOwned=[&](const fs::path& file){
            auto flags=GetFileAttributesW(file.c_str());
            if(flags==INVALID_FILE_ATTRIBUTES)return GetLastError()==ERROR_FILE_NOT_FOUND;
            return !(flags&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))&&DeleteFileW(file.c_str());
        };
        if(!removeOwned(temporary))return;
        auto commit=[&]{
            std::lock_guard<std::mutex> guard(io);
            std::lock_guard<std::mutex> state(control);
            if(!active()||indexRevision!=revision||!Safe(path.parent_path())||!Safe(path))return;
            auto flags=GetFileAttributesW(destination.c_str());
            if(flags!=INVALID_FILE_ATTRIBUTES&&flags&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))return;
            if(count?MoveFileExW(temporary.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH):
                removeOwned(destination)){
                ownsTemp=false;
                indexDirty=false;
                indexBytes=count?data.size():0;
                status.indexBytes=indexBytes;
                indexStagingBytes=0;
                reservation=0;
            }
        };
        if(!count){commit();return;}
        {
            std::lock_guard<std::recursive_mutex> budget(BackupStorageMutex());
            const auto backup=c.backupLedger.empty()?0:BackupStorageUsage(c.backupLedger);
            std::lock_guard<std::mutex> guard(io);
            std::lock_guard<std::mutex> state(control);
            if(!active()||indexRevision!=revision)return;
            indexBytes=IndexFileBytes(destination);
            status.indexBytes=indexBytes;
            const auto occupied=backup+usedBytes+indexBytes+FolderIndexReserve;
            if(occupied>c.limit||data.size()>c.limit-occupied)return;
            reservation=data.size();
            indexStagingBytes=reservation;
        }
        {
            IndexHandle output(CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,
                FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
            if(output.value!=INVALID_HANDLE_VALUE){
                ownsTemp=true;
                DWORD written=0;
                if(!WriteFile(output.value,data.data(),DWORD(data.size()),&written,nullptr)||
                    written!=data.size()||!FlushFileBuffers(output.value))
                    throw std::runtime_error("cache entry index write");
            }
        }
        if(ownsTemp)commit();
        if(ownsTemp&&Safe(path)&&Safe(temporary))DeleteFileW(temporary.c_str());
        ownsTemp=false;
    }catch(...){
        if(ownsTemp&&Safe(path.parent_path())&&Safe(path)&&Safe(temporary))DeleteFileW(temporary.c_str());
        // A failed checkpoint leaves the previous snapshot usable.
    }
    if(reservation){
        std::lock_guard<std::mutex> guard(io);
        indexStagingBytes=0;
    }
}
