// Included by ImageExport.cpp to share its source handles and verified copy routine.
namespace directCopy {
enum class Choice { Cancel, Replace, Skip, Rename };
struct Snapshot {
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO basic{};
};
Snapshot ReadSnapshot(HANDLE file){
    Snapshot snapshot;
    Check(GetFileInformationByHandle(file,&snapshot.info));
    Check(GetFileInformationByHandleEx(file,FileBasicInfo,&snapshot.basic,sizeof(snapshot.basic)));
    return snapshot;
}
bool SameFile(const BY_HANDLE_FILE_INFORMATION& a,const BY_HANDLE_FILE_INFORMATION& b){
    return a.dwVolumeSerialNumber==b.dwVolumeSerialNumber&&
        a.nFileIndexHigh==b.nFileIndexHigh&&a.nFileIndexLow==b.nFileIndexLow;
}
bool Ordinary(const Snapshot& s){
    return !(s.info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
bool Unchanged(const Snapshot& a,const Snapshot& b){
    return SameFile(a.info,b.info)&&a.basic.ChangeTime.QuadPart==b.basic.ChangeTime.QuadPart&&
        a.basic.LastWriteTime.QuadPart==b.basic.LastWriteTime.QuadPart&&
        a.info.nFileSizeHigh==b.info.nFileSizeHigh&&a.info.nFileSizeLow==b.info.nFileSizeLow;
}
std::optional<Snapshot> SnapshotPath(const fs::path& path){
    File file(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr));
    if(file.h!=INVALID_HANDLE_VALUE)return ReadSnapshot(file.h);
    if(GetLastError()==ERROR_FILE_NOT_FOUND)return {};
    winrt::throw_last_error();
}
struct Target {
    fs::path original;
    std::optional<Snapshot> existing;
    bool duplicate=false, protectedSource=false;
};
struct Plan {
    fs::path folder,displayFolder;
    File directory;
    std::vector<Entry> entries;
    std::vector<Target> targets;
    std::set<std::wstring> reserved;
    size_t collisions=0;
};
Plan Prepare(const std::vector<std::wstring>& files,const fs::path& folder){
    Plan plan;
    plan.displayFolder=fs::absolute(folder);
    plan.directory=File(CreateFileW(plan.displayFolder.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,
        nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr));
    Check(plan.directory.h!=INVALID_HANDLE_VALUE);
    if(!(ReadSnapshot(plan.directory.h).info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))
        throw std::runtime_error("コピー先はフォルダーを指定してください。");
    std::vector<wchar_t> path(32768);
    const auto length=GetFinalPathNameByHandleW(plan.directory.h,path.data(),DWORD(path.size()),FILE_NAME_OPENED);
    Check(length&&length<path.size());
    plan.folder=path.data();
    plan.entries=Inputs(files);

    std::map<std::wstring,fs::path> existing;
    std::set<std::wstring> ambiguous,seen;
    for(const auto& item:fs::directory_iterator(plan.folder)){
        auto key=NameKey(item.path().filename().wstring());
        if(!existing.emplace(key,item.path()).second)ambiguous.insert(key);
        plan.reserved.insert(std::move(key));
    }
    for(const auto& entry:plan.entries)plan.reserved.insert(NameKey(entry.source.filename().wstring()));
    for(const auto& entry:plan.entries){
        Target target;
        auto name=entry.source.filename();
        const auto key=NameKey(name.wstring());
        target.original=plan.folder/name;
        auto found=existing.find(key);
        if(found!=existing.end()){
            target.original=found->second;
            target.existing=SnapshotPath(target.original);
            if(!target.existing)throw std::runtime_error("コピー先の一覧が変わりました。選び直してください。");
            target.protectedSource=ambiguous.count(key)||!Ordinary(*target.existing)||
                std::any_of(plan.entries.begin(),plan.entries.end(),[&](const Entry& source){
                    return SameFile(source.info,target.existing->info);
                });
            ++plan.collisions;
        }
        target.duplicate=!seen.insert(key).second;
        plan.targets.push_back(std::move(target));
    }
    return plan;
}
fs::path ReserveAlternate(Plan& plan,const fs::path& name){
    for(size_t sequence=2;;++sequence){
        auto alternate=name.stem().wstring()+L" ("+std::to_wstring(sequence)+L")"+name.extension().wstring();
        if(plan.reserved.insert(NameKey(alternate)).second)return plan.folder/alternate;
    }
}
bool RenameHandle(HANDLE handle,const fs::path& to){
    const auto name=to.wstring();
    const DWORD bytes=DWORD(name.size()*sizeof(wchar_t));
    const DWORD size=DWORD(offsetof(FILE_RENAME_INFO,FileName))+bytes+sizeof(wchar_t);
    std::vector<std::max_align_t> storage((size+sizeof(std::max_align_t)-1)/sizeof(std::max_align_t));
    auto info=reinterpret_cast<FILE_RENAME_INFO*>(storage.data());
    info->ReplaceIfExists=FALSE;
    info->RootDirectory=nullptr;
    info->FileNameLength=bytes;
    memcpy(info->FileName,name.data(),bytes);
    return SetFileInformationByHandle(handle,FileRenameInfo,info,size)!=FALSE;
}
bool DeleteHandle(HANDLE handle){
    FILE_DISPOSITION_INFO disposition{TRUE};
    return SetFileInformationByHandle(handle,FileDispositionInfo,&disposition,sizeof(disposition))!=FALSE;
}
bool Publish(HANDLE staged,const Target& target,const fs::path& output,std::wstring& note){
    if(!target.existing||output!=target.original)return RenameHandle(staged,output);
    // Lock the exact confirmed object against writes and deletion. Never replace by pathname.
    File old(CreateFileW(output.c_str(),FILE_READ_ATTRIBUTES|DELETE,FILE_SHARE_READ,nullptr,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    if(old.h==INVALID_HANDLE_VALUE)return false;
    const auto current=ReadSnapshot(old.h);
    if(!Ordinary(current)||!Unchanged(*target.existing,current))return false;
    const auto backup=output.parent_path()/(L".Kuni-copy-original-"+Unique()+L".part");
    auto recoveryNote=L"置換前のファイルの保全場所: "+backup.wstring();
    if(!RenameHandle(old.h,backup))return false;
    auto restore=[&]{
        if(!RenameHandle(old.h,output))note=std::move(recoveryNote);
    };
    try{
        if(!RenameHandle(staged,output)){restore();return false;}
    }catch(...){restore();throw;}
    if(!DeleteHandle(old.h))note=std::move(recoveryNote);
    return true;
}
ExportResult Run(Plan plan,Choice choice,Progress& progress){
    ExportResult result;
    result.destination=plan.displayFolder;
    size_t fresh=0,replaced=0,skipped=0,renamed=0,failed=0;
    std::wstring details;
    auto record=[&](const fs::path& path,const std::wstring& message){
        if(details.size()<3500)details+=L"\r\n"+path.filename().wstring()+L"："+message;
    };
    if(choice==Choice::Cancel)return result;
    progress.count=plan.entries.size();
    uint64_t bytes=0;
    for(const auto& e:plan.entries){
        if(e.size>UINT64_MAX/2-bytes)throw std::runtime_error("コピー容量の合計が上限を超えています。");
        bytes+=e.size;
    }
    progress.total=2*bytes;
    for(size_t i=0;i<plan.entries.size();++i){
        if(progress.cancel)break;
        auto& entry=plan.entries[i];
        auto& target=plan.targets[i];
        if(target.existing&&(choice==Choice::Skip||(choice==Choice::Replace&&target.protectedSource))){
            ++skipped;
            if(choice==Choice::Replace)record(target.original,L"元画像、リンク、または同名の別項目を保護しました。");
            progress.done+=2*entry.size;++progress.files;
            continue;
        }
        const bool alternate=target.duplicate||(target.existing&&choice==Choice::Rename);
        auto output=target.original;
        std::wstring note;
        fs::path temp;
        File staged;
        bool published=false;
        try{
            if(alternate)output=ReserveAlternate(plan,entry.source.filename());
            temp=plan.folder/(L".Kuni-copy-"+Unique()+L".part");
            staged=File(CreateFileW(temp.c_str(),GENERIC_READ|GENERIC_WRITE|DELETE,0,nullptr,
                CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
            Check(staged.h!=INVALID_HANDLE_VALUE);
            Copy(entry,staged.h,progress);
            Check(SetFileTime(staged.h,&entry.info.ftCreationTime,nullptr,&entry.info.ftLastWriteTime));
            Check(FlushFileBuffers(staged.h));
            Verify(entry,staged.h,0,progress);
            Cancelled(progress);
            published=Publish(staged.h,target,output,note);
            if(!published)throw std::runtime_error("コピー先が変わったか、アクセスできません。");
            if(alternate)++renamed;
            else if(target.existing)++replaced;
            else ++fresh;
        }catch(const winrt::hresult_error& e){
            ++failed;record(output,e.message().c_str());
        }catch(const std::exception& e){
            ++failed;record(output,winrt::to_hstring(e.what()).c_str());
        }
        if(!published&&staged.h!=INVALID_HANDLE_VALUE&&!DeleteHandle(staged.h))
            record(output,L"作業ファイルを削除できませんでした: "+temp.wstring());
        if(!note.empty())record(output,note);
        ++progress.files;
    }
    result.committed=fresh+replaced+renamed;
    const auto remaining=plan.entries.size()-result.committed-skipped-failed;
    result.success=failed==0&&remaining==0;
    result.message=L"新規コピー "+std::to_wstring(fresh)+L"／上書き "+std::to_wstring(replaced)+
        L"／別名保存 "+std::to_wstring(renamed)+L"／スキップ "+std::to_wstring(skipped)+
        L"／失敗 "+std::to_wstring(failed)+L"／未処理 "+std::to_wstring(remaining)+L" 枚"+details;
    return result;
}
}
