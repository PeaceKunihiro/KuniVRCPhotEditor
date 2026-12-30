// Included by ImageExport.cpp to share its source handles and verified copy routine.
namespace directCopy {
enum class Choice { Cancel, Replace, Skip, Rename };
struct Snapshot {
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO basic{};
    bool changeTimeKnown=false;
};
bool Unsupported(DWORD error){
    return error==ERROR_INVALID_FUNCTION||error==ERROR_NOT_SUPPORTED||
        error==ERROR_CALL_NOT_IMPLEMENTED||error==ERROR_INVALID_PARAMETER;
}
[[noreturn]] void FileError(const wchar_t* operation,DWORD error){
    auto code=HRESULT_FROM_WIN32(error?error:ERROR_GEN_FAILURE);
    const winrt::hresult_error cause(code);
    auto message=std::wstring(operation)+L"\r\n"+cause.message().c_str()+
        L" (Windows "+std::to_wstring(error)+L")";
    throw winrt::hresult_error(code,message);
}
Snapshot ReadSnapshot(HANDLE file){
    Snapshot snapshot;
    if(!GetFileInformationByHandle(file,&snapshot.info))FileError(L"出力先ファイルの情報を取得できませんでした。",GetLastError());
    snapshot.changeTimeKnown=GetFileInformationByHandleEx(file,FileBasicInfo,&snapshot.basic,sizeof(snapshot.basic))!=FALSE;
    if(!snapshot.changeTimeKnown){
        const auto error=GetLastError();
        if(!Unsupported(error))FileError(L"出力先ファイルの更新情報を取得できませんでした。",error);
    }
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
    return a.changeTimeKnown&&b.changeTimeKnown&&SameFile(a.info,b.info)&&a.basic.ChangeTime.QuadPart==b.basic.ChangeTime.QuadPart&&
        a.basic.LastWriteTime.QuadPart==b.basic.LastWriteTime.QuadPart&&
        a.info.nFileSizeHigh==b.info.nFileSizeHigh&&a.info.nFileSizeLow==b.info.nFileSizeLow;
}
std::optional<Snapshot> SnapshotPath(const fs::path& path){
    File file(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr));
    if(file.get()!=INVALID_HANDLE_VALUE)return ReadSnapshot(file.get());
    if(GetLastError()==ERROR_FILE_NOT_FOUND)return {};
    FileError(L"同名ファイルを確認できませんでした。",GetLastError());
}
struct Target {
    fs::path original;
    std::optional<Snapshot> existing;
    bool duplicate=false, protectedSource=false;
};
struct Plan {
    fs::path folder,displayFolder;
    File directory;
    BY_HANDLE_FILE_INFORMATION directoryInfo{};
    std::vector<Entry> entries;
    std::vector<Target> targets;
    std::set<std::wstring> reserved;
    size_t collisions=0;
    bool pathFallback=false;
};
File OpenDestination(const fs::path& folder){
    return File(CreateFileW(folder.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,
        nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr));
}
void CheckDestination(const Plan& plan){
    auto directory=OpenDestination(plan.folder);
    if(directory.get()==INVALID_HANDLE_VALUE)FileError(L"コピー先を開けませんでした。",GetLastError());
    BY_HANDLE_FILE_INFORMATION info{};
    if(!GetFileInformationByHandle(directory.get(),&info))FileError(L"コピー先を確認できませんでした。",GetLastError());
    if(!(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)||!SameFile(plan.directoryInfo,info))
        throw std::runtime_error("コピー先フォルダーが選択時と異なります。");
}
Plan Prepare(const std::vector<std::wstring>& files,const fs::path& folder,
    decltype(&GetFinalPathNameByHandleW) queryFinalPath=GetFinalPathNameByHandleW){
    Plan plan;
    plan.displayFolder=fs::absolute(folder);
    plan.directory=OpenDestination(plan.displayFolder);
    if(plan.directory.get()==INVALID_HANDLE_VALUE)FileError(L"保存先フォルダーを開けませんでした。",GetLastError());
    if(!GetFileInformationByHandle(plan.directory.get(),&plan.directoryInfo))
        FileError(L"保存先フォルダーの情報を取得できませんでした。",GetLastError());
    if(!(plan.directoryInfo.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))
        throw std::runtime_error("コピー先はフォルダーを指定してください。");
    std::vector<wchar_t> path(32768);
    const auto length=queryFinalPath(plan.directory.get(),path.data(),DWORD(path.size()),FILE_NAME_OPENED);
    if(!length){
        const auto error=GetLastError();
        if(!Unsupported(error))FileError(L"保存先のパスを解決できませんでした。",error);
        plan.folder=plan.displayFolder;
        plan.pathFallback=true;
    }else{
        if(length>=path.size())FileError(L"保存先のパスが長すぎます。",ERROR_FILENAME_EXCED_RANGE);
        plan.folder=path.data();
    }
    CheckDestination(plan);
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
void PublishNewByPath(HANDLE staged,const fs::path& temp,const fs::path& output){
    BY_HANDLE_FILE_INFORMATION stagedInfo{};
    if(!GetFileInformationByHandle(staged,&stagedInfo))
        FileError(L"作業ファイルを確認できませんでした。",GetLastError());
    const auto current=SnapshotPath(temp);
    if(!current||!Ordinary(*current)||!SameFile(stagedInfo,current->info))
        throw std::runtime_error("作業ファイルが入れ替わりました。");
    if(!MoveFileExW(temp.c_str(),output.c_str(),0))
        FileError(L"新しいコピー先ファイルを確定できませんでした。",GetLastError());
}
bool Publish(File& staged,const fs::path& temp,const Target& target,const fs::path& output,std::wstring& note){
    if(!target.existing||output!=target.original){
        if(RenameHandle(staged.get(),output))return true;
        const auto error=GetLastError();
        if(!Unsupported(error))FileError(L"新しいコピー先ファイルを確定できませんでした。",error);
        // The pathname operation also refuses to replace an existing destination.
        PublishNewByPath(staged.get(),temp,output);
        return true;
    }
    // Lock the exact confirmed object against writes and deletion. Never replace by pathname.
    File old(CreateFileW(output.c_str(),FILE_READ_ATTRIBUTES|DELETE,FILE_SHARE_READ,nullptr,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    if(old.get()==INVALID_HANDLE_VALUE)FileError(L"既存ファイルを上書き用に開けませんでした。",GetLastError());
    const auto current=ReadSnapshot(old.get());
    if(!Ordinary(current)||!Unchanged(*target.existing,current))return false;
    const auto backup=output.parent_path()/(L".Kuni-copy-original-"+Unique()+L".part");
    auto recoveryNote=L"置換前のファイルの保全場所: "+backup.wstring();
    if(!RenameHandle(old.get(),backup))FileError(L"既存ファイルを上書き前に保全できませんでした。",GetLastError());
    auto restore=[&]{
        if(!RenameHandle(old.get(),output))note=std::move(recoveryNote);
    };
    try{
        if(!RenameHandle(staged.get(),output)){restore();return false;}
    }catch(...){restore();throw;}
    if(!DeleteHandle(old.get()))note=std::move(recoveryNote);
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
        if(target.existing&&(choice==Choice::Skip||(choice==Choice::Replace&&
            (target.protectedSource||!target.existing->changeTimeKnown)))){
            ++skipped;
            if(choice==Choice::Replace)record(target.original,target.protectedSource?
                L"元画像、リンク、または同名の別項目を保護しました。":
                L"更新情報を取得できないため上書きを見送りました。連番で別名保存できます。");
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
            if(plan.pathFallback)CheckDestination(plan);
            temp=plan.folder/(L".Kuni-copy-"+Unique()+L".part");
            staged=File(CreateFileW(temp.c_str(),GENERIC_READ|GENERIC_WRITE|DELETE,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,
                CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
            if(staged.get()==INVALID_HANDLE_VALUE)FileError(L"保存先に作業ファイルを作成できませんでした。",GetLastError());
            Copy(entry,staged.get(),progress);
            if(!SetFileTime(staged.get(),&entry.info.ftCreationTime,nullptr,&entry.info.ftLastWriteTime)){
                const auto error=GetLastError();
                if(!Unsupported(error))FileError(L"コピーしたファイルの日時を設定できませんでした。",error);
            }
            Check(FlushFileBuffers(staged.get()));
            Verify(entry,staged.get(),0,progress);
            Cancelled(progress);
            if(plan.pathFallback)CheckDestination(plan);
            published=Publish(staged,temp,target,output,note);
            if(!published)throw std::runtime_error("コピー先が変わったか、アクセスできません。");
            if(alternate)++renamed;
            else if(target.existing)++replaced;
            else ++fresh;
        }catch(const winrt::hresult_error& e){
            ++failed;record(output,e.message().c_str());
        }catch(const std::exception& e){
            ++failed;record(output,winrt::to_hstring(e.what()).c_str());
        }
        if(!published&&staged.get()!=INVALID_HANDLE_VALUE&&!DeleteHandle(staged.get()))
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
