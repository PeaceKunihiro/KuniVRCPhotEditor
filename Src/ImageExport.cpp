#include "ViewerRuntime.h"
#include "OverwriteRecovery.h"
#include "MyList.h"
#include "ImageExport.h"
#include "FileIo.h"
#include "ZipCrc32.h"
#include "SevenZip.h"
#include "ViewerSettings.h"
#include <windowsx.h>
#include <future>
#include <set>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <optional>
#include <wrl/implements.h>

namespace {
using File = winrt::file_handle;
void Check(BOOL ok){if(!ok)winrt::throw_last_error();}
void Seek(HANDLE h,uint64_t offset){LARGE_INTEGER p{};p.QuadPart=offset;Check(SetFilePointerEx(h,p,nullptr,FILE_BEGIN));}
uint64_t Position(HANDLE h){LARGE_INTEGER zero{},p{};Check(SetFilePointerEx(h,zero,&p,FILE_CURRENT));return p.QuadPart;}
void Write(HANDLE file, const void* bytes, DWORD count) {
    const auto status = file_io::WriteExact(file, bytes, count);
    if (status == file_io::TransferStatus::Failed) winrt::throw_last_error();
    if (status == file_io::TransferStatus::Short) throw std::runtime_error("Incomplete export write");
}
void U16(HANDLE h,uint16_t value){BYTE b[]{BYTE(value),BYTE(value>>8)};Write(h,b,2);}
void U32(HANDLE h,uint32_t value){U16(h,uint16_t(value));U16(h,uint16_t(value>>16));}
bool ClassicZip(size_t count,uint64_t bytes){return count<65535&&bytes<0xffffffffull;}
std::wstring NameKey(const std::wstring& name){std::wstring out(name.size(),0);if(!name.empty()&&!LCMapStringEx(LOCALE_NAME_INVARIANT,LCMAP_UPPERCASE,name.data(),int(name.size()),out.data(),int(out.size()),nullptr,nullptr,0))winrt::throw_last_error();return out;}
struct Entry {
    fs::path source;std::wstring name;std::string utf8;File input;
    BY_HANDLE_FILE_INFORMATION info{};uint64_t size=0,dataOffset=0;uint32_t crc=0,offset=0;WORD date=0x21,time=0;
};
std::vector<Entry> Inputs(const std::vector<std::wstring>& paths,const std::function<void()>& checkpoint={}){
    std::vector<Entry> entries;std::set<std::wstring> originals,used;std::set<std::tuple<DWORD,DWORD,DWORD>> identities;
    for(auto& path:paths)originals.insert(NameKey(fs::path(path).filename().wstring()));
    for(auto& path:paths){
        if(checkpoint)checkpoint();
        if(overwrite::IsWorkFile(path))continue;
        auto ext=fs::path(path).extension().wstring();if(!Same(ext,L".png")&&!Same(ext,L".jpg")&&!Same(ext,L".jpeg")&&!Same(ext,L".webp"))throw std::runtime_error("Export supports PNG/JPEG/WebP images only");
        Entry entry;entry.source=path;
        entry.input=File(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
        if(entry.input.get()==INVALID_HANDLE_VALUE)throw std::runtime_error(winrt::to_string(path+L"：読取り不可（使用中・アクセス権を確認してください）。"));
        Check(GetFileInformationByHandle(entry.input.get(),&entry.info));
        if(entry.info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))throw std::runtime_error("Export source is a directory or link");
        if(!identities.emplace(entry.info.dwVolumeSerialNumber,entry.info.nFileIndexHigh,entry.info.nFileIndexLow).second)continue;
        entry.size=(uint64_t(entry.info.nFileSizeHigh)<<32)|entry.info.nFileSizeLow;
        entry.name=entry.source.filename().wstring();auto base=entry.source.stem().wstring();int sequence=2;
        if(used.count(NameKey(entry.name)))do{entry.name=base+L" ("+std::to_wstring(sequence++)+L")"+ext;}while(used.count(NameKey(entry.name))||originals.count(NameKey(entry.name)));
        used.insert(NameKey(entry.name));entry.utf8=winrt::to_string(entry.name);
        if(entry.utf8.size()>65535)throw std::runtime_error("Export filename is too long");
        FILETIME local{};if(FileTimeToLocalFileTime(&entry.info.ftLastWriteTime,&local))FileTimeToDosDateTime(&local,&entry.date,&entry.time);
        entries.push_back(std::move(entry));
    }
    if(entries.empty())throw std::runtime_error("No selected images");return entries;
}
struct Progress {std::atomic<uint64_t> total{0},done{0};std::atomic<size_t> files{0},count{0};std::atomic<bool> cancel{false};std::atomic<int> phase{0};
#ifdef KUNI_ENABLE_TESTS
std::function<void()> afterChunk;
#endif
};
void Cancelled(const Progress& p){if(p.cancel)throw std::runtime_error("エクスポートをキャンセルしました。");}
std::wstring Unique(){GUID id{};winrt::check_hresult(CoCreateGuid(&id));wchar_t text[40]{};StringFromGUID2(id,text,40);return text;}
void Verify(Entry& entry,HANDLE output,uint64_t offset,Progress& p){
    Seek(entry.input.get(),0);Seek(output,offset);std::vector<BYTE> a(1024*1024),b(a.size());uint64_t remain=entry.size;uint32_t crc=~0u;
    while (remain) {
        Cancelled(p);
        const auto count = DWORD(std::min<uint64_t>(remain, a.size()));
        const auto source = file_io::ReadExact(entry.input.get(), a.data(), count);
        if (source == file_io::TransferStatus::Failed) winrt::throw_last_error();
        const auto written = file_io::ReadExact(output, b.data(), count);
        if (written == file_io::TransferStatus::Failed) winrt::throw_last_error();
        if (source != file_io::TransferStatus::Complete || written != file_io::TransferStatus::Complete ||
            !std::equal(a.begin(), a.begin() + count, b.begin()))
            throw std::runtime_error("Export content verification failed");
        crc = UpdateZipCrc32(crc, b.data(), count);
        remain -= count;
        p.done += count;
    }
    if((~crc)!=entry.crc)throw std::runtime_error("Export CRC verification failed");
}
void Copy(Entry& entry,HANDLE output,Progress& p){
    Seek(entry.input.get(),0);std::vector<BYTE> block(1024*1024);uint64_t remain=entry.size;uint32_t crc=~0u;
    while (remain) {
        Cancelled(p);
        const auto count = DWORD(std::min<uint64_t>(remain, block.size()));
        const auto status = file_io::ReadExact(entry.input.get(), block.data(), count);
        if (status == file_io::TransferStatus::Failed) winrt::throw_last_error();
        if (status == file_io::TransferStatus::Short) throw std::runtime_error("Export source changed or was truncated");
        Write(output, block.data(), count);
        crc = UpdateZipCrc32(crc, block.data(), count);
        remain -= count;
        p.done += count;
#ifdef KUNI_ENABLE_TESTS
        if (p.afterChunk) p.afterChunk();
#endif
    }
    entry.crc=~crc;
}
// Stored ZIP entries, UTF-8 names, data descriptors and the classic central directory.
// ZIP64 is deliberately refused before creating output.
void ZipHeader(HANDLE out,Entry& e){
    e.offset=uint32_t(Position(out));U32(out,0x04034b50);U16(out,20);U16(out,0x0808);U16(out,0);U16(out,e.time);U16(out,e.date);U32(out,0);U32(out,0);U32(out,0);U16(out,uint16_t(e.utf8.size()));U16(out,0);Write(out,e.utf8.data(),DWORD(e.utf8.size()));e.dataOffset=Position(out);
}
void ZipDirectory(HANDLE out,const std::vector<Entry>& entries){
    auto offset=Position(out);
    for(auto& e:entries){U32(out,0x02014b50);U16(out,20);U16(out,20);U16(out,0x0808);U16(out,0);U16(out,e.time);U16(out,e.date);U32(out,e.crc);U32(out,uint32_t(e.size));U32(out,uint32_t(e.size));U16(out,uint16_t(e.utf8.size()));U16(out,0);U16(out,0);U16(out,0);U16(out,0);U32(out,0);U32(out,e.offset);Write(out,e.utf8.data(),DWORD(e.utf8.size()));}
    auto length=Position(out)-offset;U32(out,0x06054b50);U16(out,0);U16(out,0);U16(out,uint16_t(entries.size()));U16(out,uint16_t(entries.size()));U32(out,uint32_t(length));U32(out,uint32_t(offset));U16(out,0);
}
void ExternalExport(std::vector<Entry>& entries,const fs::path& archive,const SevenZipOptions& options,const std::wstring& secret,Progress& p,std::vector<fs::path>& files,std::vector<fs::path>& folders){
    if(options.encrypted)ValidateSevenZipPassword(options,secret);
    auto input=archive.parent_path()/L"input",verify=archive.parent_path()/L"verify",list=archive.parent_path()/L"images.txt";
    Check(CreateDirectoryW(input.c_str(),nullptr));folders.push_back(input);Check(CreateDirectoryW(verify.c_str(),nullptr));folders.push_back(verify);
    std::set<std::wstring> expected;
    for(auto& e:entries){Cancelled(p);if(e.name.find_first_of(L"\r\n")!=std::wstring::npos)throw std::runtime_error("改行を含む画像名は7-Zip連携で利用できません。");expected.insert(e.name);auto path=input/e.name;File out(CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));Check(out.get()!=INVALID_HANDLE_VALUE);files.push_back(path);Copy(e,out.get(),p);Check(FlushFileBuffers(out.get()));Verify(e,out.get(),0,p);}
    files.push_back(list);{std::ofstream output(list,std::ios::binary);for(auto& e:entries)output<<e.utf8<<"\r\n";output.flush();if(!output)throw std::runtime_error("7-Zip入力一覧を作成できません。");}
    auto run=[&](std::vector<std::wstring> args){args.insert(args.end(),{L"-sccUTF-8",L"-scsUTF-8",L"-bd",L"-y"});if(options.encrypted&&args.front()==L"a")args.push_back(L"-p");auto result=RunSevenZip(options,args,input,secret,p.cancel);if(result.code!=0)throw std::runtime_error(winrt::to_string(L"7-Zip "+args.front()+L" 処理に失敗しました（終了コード "+std::to_wstring(result.code)+L"）。完成品は作成しません。"));return result;};
    p.phase=1;std::vector<std::wstring> args{L"a",options.seven?L"-t7z":L"-tzip",L"-mx="+std::to_wstring(options.level),L"-mmt=2",L"-spd"};if(options.encrypted){if(options.seven){if(options.encryptNames)args.push_back(L"-mhe=on");}else args.push_back(L"-mem=AES256");}args.push_back(archive.wstring());args.push_back(L"@"+list.wstring());run(std::move(args));
    p.phase=2;run({L"t",archive.wstring()});auto listing=run({L"l",L"-slt",L"-ba",archive.wstring()});
    std::set<std::wstring> found;std::istringstream lines(listing.output);std::string line;
    while(std::getline(lines,line)){if(!line.empty()&&line.back()=='\r')line.pop_back();if(line.rfind("Path = ",0)==0){auto name=std::wstring(winrt::to_hstring(line.substr(7)));if(!expected.count(name)||!found.insert(name).second)throw std::runtime_error("7-Zip格納ファイルの名前・重複が不正です。");}if(line.rfind("Symbolic Link = ",0)==0||line.rfind("Hard Link = ",0)==0||(line.rfind("Attributes = ",0)==0&&line.substr(13).find('D')!=std::string::npos))throw std::runtime_error("7-Zip格納対象に予期しないフォルダー・リンクがあります。");}
    if(found!=expected)throw std::runtime_error("7-Zip格納画像数が一致しません。");
    // The checked archive contains only the expected flat names. Extract into a new owned directory.
    for(auto& e:entries)files.push_back(verify/e.name);
    run({L"e",L"-o"+verify.wstring(),archive.wstring()});size_t count=0;
    for(auto& item:fs::directory_iterator(verify)){auto attributes=GetFileAttributesW(item.path().c_str());if((attributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||!expected.count(item.path().filename().wstring()))throw std::runtime_error("7-Zip検証用フォルダーの内容が不正です。");++count;}
    if(count!=entries.size())throw std::runtime_error("7-Zip展開画像数が一致しません。");
    for(auto& e:entries){Cancelled(p);File output(CreateFileW((verify/e.name).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));Check(output.get()!=INVALID_HANDLE_VALUE);LARGE_INTEGER size{};Check(GetFileSizeEx(output.get(),&size));if(uint64_t(size.QuadPart)!=e.size)throw std::runtime_error("7-Zip展開画像サイズが一致しません。");Verify(e,output.get(),0,p);++p.files;}
}
struct ExportResult {bool success=false;std::wstring message;fs::path destination;size_t committed=0;};
ExportResult Export(const std::vector<std::wstring>& paths,const fs::path& destination,bool zip,Progress& p,const std::function<void()>& beforePublish={},const SevenZipOptions* external=nullptr,const std::wstring& secret=L""){
    ExportResult result;result.destination=destination;fs::path currentSource,stage;bool created=false;std::vector<fs::path> outputs,externalFiles,externalFolders;
    try{
        Cancelled(p);if(fs::exists(destination))throw std::runtime_error("出力先は既に存在します。別名を指定してください。");
        auto entries=Inputs(paths,[&]{Cancelled(p);});uint64_t bytes=0,zipBytes=22;
        for(auto& e:entries){if(zip&&!external&&e.size>=0xffffffffull)throw std::runtime_error("ZIP64が必要な画像です。フォルダー形式を選んでください。");if(e.size>(external?(UINT64_MAX-16*1024*1024)/3:UINT64_MAX/2)-bytes)throw std::runtime_error("Export size exceeds supported progress range");bytes+=e.size;zipBytes+=e.size+30+16+46+e.utf8.size()*2;}
        if(zip&&!external&&!ClassicZip(entries.size(),zipBytes))throw std::runtime_error("ZIPは4GiB未満・65,534件までです。フォルダー形式を選んでください。");
        p.count=entries.size();p.total=bytes*(external?3:2);p.phase=0;auto parent=destination.parent_path();if(parent.empty()||!fs::is_directory(parent))throw std::runtime_error("出力先の親フォルダーを確認してください。");
        ULARGE_INTEGER available{};Check(GetDiskFreeSpaceExW(parent.c_str(),&available,nullptr,nullptr));if(available.QuadPart<(external?bytes*3+16*1024*1024:(zip?zipBytes:bytes)))throw std::runtime_error("出力先の空き容量が不足しています。");
        stage=parent/(L".Kuni-export-"+Unique()+(external?(external->seven?L".7z":L".zip"):(zip?L".part":L"")));
        if(external){
            auto workspace=stage;workspace+=L".work";Check(CreateDirectoryW(workspace.c_str(),nullptr));externalFolders.push_back(workspace);stage=workspace/(external->seven?L"archive.7z":L"archive.zip");
            ExternalExport(entries,stage,*external,secret,p,externalFiles,externalFolders);created=true;
        }else if(zip){
            File output(CreateFileW(stage.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));Check(output.get()!=INVALID_HANDLE_VALUE);created=true;
            for(auto& e:entries){currentSource=e.source;Cancelled(p);ZipHeader(output.get(),e);Copy(e,output.get(),p);U32(output.get(),0x08074b50);U32(output.get(),e.crc);U32(output.get(),uint32_t(e.size));U32(output.get(),uint32_t(e.size));}
            ZipDirectory(output.get(),entries);Check(FlushFileBuffers(output.get()));
            for(auto& e:entries){currentSource=e.source;Verify(e,output.get(),e.dataOffset,p);++p.files;}
        }else{
            Check(CreateDirectoryW(stage.c_str(),nullptr));created=true;
            for(auto& e:entries){currentSource=e.source;Cancelled(p);File output(CreateFileW((stage/e.name).c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));Check(output.get()!=INVALID_HANDLE_VALUE);outputs.push_back(stage/e.name);Copy(e,output.get(),p);Check(FlushFileBuffers(output.get()));Verify(e,output.get(),0,p);Check(SetFileTime(output.get(),&e.info.ftCreationTime,nullptr,&e.info.ftLastWriteTime));++p.files;}
        }
        currentSource.clear();Cancelled(p);if(beforePublish)beforePublish();Cancelled(p);Check(file_io::PublishNew(stage,destination));created=false;result.success=true;result.message=std::to_wstring(entries.size())+L"枚をエクスポートしました。\r\n"+destination.wstring();
    }catch(const winrt::hresult_error& e){result.message=e.message().c_str();}
    catch(const std::exception& e){result.message=winrt::to_hstring(e.what()).c_str();}
    catch(...){result.message=L"エクスポートに失敗しました。";}
    if(!result.success&&!currentSource.empty())result.message=currentSource.filename().wstring()+L"："+result.message;
    if(external&&!stage.empty()&&fs::exists(stage))created=true;
    if(created){std::error_code error;if(zip)fs::remove(stage,error);else{for(auto& output:outputs){std::error_code ignored;fs::remove(output,ignored);}fs::remove(stage,error);}if(error)result.message+=L"\r\n作業物を削除できません："+stage.wstring();}
    for(auto& path:externalFiles){std::error_code error;fs::remove(path,error);if(error)result.message+=L"\r\n作業物を削除できません："+path.wstring();}
    for(auto at=externalFolders.rbegin();at!=externalFolders.rend();++at){std::error_code error;fs::remove(*at,error);if(error)result.message+=L"\r\n作業フォルダーを確認してください："+at->wstring();}
    return result;
}

HWND progressWindow{};Progress progress;
#include "DirectImageCopy.inl"
#include "DirectCopyConfirmation.inl"
std::future<ExportResult> worker;
std::future<directCopy::Plan> copyPlanning;
bool busy=false,exitRequested=false,direct=false;
fs::path completed;
#ifdef KUNI_ENABLE_TESTS
std::function<int(HMENU)> menuFixture;std::exception_ptr menuFixtureError;
std::function<HRESULT(PCIDLIST_ABSOLUTE,UINT,PCUITEMID_CHILD_ARRAY)> explorerFixture;
#endif

constexpr UINT SetBackground=3,OpenExplorer=4;
bool SingleImageReady(){return !busy&&!app.saving&&!app.backupBusy&&!app.batchLoading&&!app.folderPending&&!app.sorting;}
void OpenImageInExplorer(const std::wstring& path){
    PIDLIST_ABSOLUTE item=nullptr;
    winrt::check_hresult(SHParseDisplayName(fs::absolute(path).c_str(),nullptr,&item,0,nullptr));
    struct Free {PIDLIST_ABSOLUTE value;~Free(){CoTaskMemFree(value);}} itemOwner{item};
    auto parent=ILCloneFull(item);if(!parent)throw std::bad_alloc();Free parentOwner{parent};
    if(!ILRemoveLastID(parent))throw std::runtime_error("画像の保存先を取得できません。");
    PCUITEMID_CHILD child=ILFindLastID(item);
    winrt::check_hresult(
#ifdef KUNI_ENABLE_TESTS
explorerFixture?explorerFixture(parent,1,&child):
#endif
SHOpenFolderAndSelectItems(parent,1,&child,0));
}
void RunImageAction(UINT action,const std::vector<std::wstring>& files){
    if(files.size()!=1||!SingleImageReady())return;
    try{
        const auto& path=files.front();std::error_code error;
        if(!fs::is_regular_file(path,error)||error)throw std::runtime_error("画像が見つからないか、アクセスできません。");
        if(action==OpenExplorer){OpenImageInExplorer(path);return;}
        if(action!=SetBackground)return;
        if(app.editing&&app.editorUi.Read().Changed()&&MessageBoxW(app.window,L"保存済みの画像を背景に設定します。未保存の編集内容は保持します。",L"背景に設定",MB_OKCANCEL|MB_ICONINFORMATION)!=IDOK)return;
        int theme=-1;auto found=app.backgroundThemes.find(path);if(found!=app.backgroundThemes.end())theme=found->second?1:0;
        RequestBackdrop(path,theme);
    }catch(const winrt::hresult_error& e){Counts(L"画像の操作に失敗しました："+std::wstring(e.message()));}
    catch(const std::exception& e){Counts(L"画像の操作に失敗しました："+std::wstring(winrt::to_hstring(e.what())));}
}
std::vector<std::wstring> pendingSavedFiles;bool waitingForSave=false;size_t excludedFolders=0;
enum class ExportMode { Archive, Folder, Direct };
constexpr int CopyCommand=5;
void StartExport(ExportMode,std::vector<std::wstring> files={});
INT_PTR CALLBACK ProgressDialog(HWND h,UINT message,WPARAM wp,LPARAM lp){
    if(message==WM_INITDIALOG){RECT bounds{0,0,494,164};AdjustWindowRectEx(&bounds,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(h,GWL_EXSTYLE)));SetWindowPos(h,nullptr,0,0,bounds.right-bounds.left,bounds.bottom-bounds.top,SWP_NOMOVE|SWP_NOZORDER);SetWindowTextW(h,L"画像のエクスポート");
        auto control=[&](const wchar_t* type,const wchar_t* text,DWORD style,int x,int y,int w,int tall,int id){auto child=CreateWindowExW(0,type,text,WS_CHILD|WS_VISIBLE|style,x,y,w,tall,h,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);};
        control(L"STATIC",L"選択画像を確認しています…",SS_LEFT,12,12,470,68,100);control(PROGRESS_CLASSW,L"",0,12,84,470,24,101);control(L"BUTTON",L"保存先を開く",WS_TABSTOP,12,124,140,28,102);control(L"BUTTON",L"キャンセル",WS_TABSTOP,342,124,140,28,IDCANCEL);EnableWindow(GetDlgItem(h,102),FALSE);
        if(direct){
            SetWindowTextW(h,L"フォルダーにコピー");
            EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|MF_GRAYED);
            control(L"EDIT",L"",WS_TABSTOP|WS_BORDER|WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,12,12,470,100,103);
            ShowWindow(GetDlgItem(h,103),SW_HIDE);
            ShowWindow(GetDlgItem(h,IDCANCEL),SW_HIDE);
        }
        ScaleUiDialog(h);return TRUE;
    }
    if(message==WM_COMMAND&&LOWORD(wp)==102){
        if(!completed.empty())ShellExecuteW(h,L"open",(direct?completed:completed.parent_path()).c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        return TRUE;
    }
    if(message==WM_CLOSE||(message==WM_COMMAND&&LOWORD(wp)==IDCANCEL)){
        if(busy){
            if(!direct){progress.cancel=true;SetDlgItemTextW(h,IDCANCEL,L"中止待ち…");EnableWindow(GetDlgItem(h,IDCANCEL),FALSE);}
        }else{DestroyWindow(h);progressWindow=nullptr;}
        return TRUE;
    }
    if(message==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);FillRect(reinterpret_cast<HDC>(wp),&r,ThemeBrush());return TRUE;}
    if(message==WM_NOTIFY&&reinterpret_cast<NMHDR*>(lp)->code==NM_CUSTOMDRAW){SetWindowLongPtrW(h,DWLP_MSGRESULT,ThemeNotify(reinterpret_cast<NMHDR*>(lp)));return TRUE;}
    if(message==WM_CTLCOLORSTATIC||message==WM_CTLCOLORBTN||message==WM_CTLCOLOREDIT)return ThemeControlColor(reinterpret_cast<HDC>(wp),reinterpret_cast<HWND>(lp));
    return FALSE;
}
void OpenProgress(bool directMode=false){
    if(progressWindow)DestroyWindow(progressWindow);completed.clear();
    direct=directMode;
    struct Template{DLGTEMPLATE dialog;WORD menu,cls,title;};
    alignas(DWORD) Template t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER,0,0,0,0,300,105},0,0,0};
    progressWindow=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&t.dialog,app.window,ProgressDialog,0);if(!progressWindow)winrt::throw_last_error();ShowWindow(progressWindow,SW_SHOWNOACTIVATE);
    progress.total=progress.done=0;progress.files=0;progress.cancel=false;progress.phase=0;
}
HRESULT FileSystemFolderPath(IShellItem* item,std::wstring& path){
    SFGAOF attributes{};
    constexpr auto required=SFGAO_FILESYSTEM|SFGAO_FOLDER;
    auto hr=item->GetAttributes(required,&attributes);
    if(FAILED(hr))return hr;
    if((attributes&required)!=required)return HRESULT_FROM_WIN32(ERROR_DIRECTORY);
    PWSTR value=nullptr;
    hr=item->GetDisplayName(SIGDN_FILESYSPATH,&value);
    std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> owned(value,CoTaskMemFree);
    if(FAILED(hr))return hr;
    if(!value||!*value)return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    path=value;
    return S_OK;
}
class CopyFolderEvents final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,IFileDialogEvents,IFileDialogControlEvents> {
public:
    static constexpr DWORD UseCurrentFolder=400;
    std::wstring destination;
    HRESULT STDMETHODCALLTYPE OnFolderChange(IFileDialog* dialog) override {
        ComPtr<IShellItem> folder;
        ComPtr<IFileDialogCustomize> controls;
        SFGAOF attributes{};
        constexpr auto required=SFGAO_FILESYSTEM|SFGAO_FOLDER;
        const bool valid=SUCCEEDED(dialog->GetFolder(&folder))&&
            SUCCEEDED(folder->GetAttributes(required,&attributes))&&(attributes&required)==required;
        if(SUCCEEDED(dialog->QueryInterface(IID_PPV_ARGS(&controls))))
            controls->SetControlState(UseCurrentFolder,valid?CDCS_ENABLEDVISIBLE:CDCS_VISIBLE);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnButtonClicked(IFileDialogCustomize* controls,DWORD id) override {
        if(id!=UseCurrentFolder)return S_OK;
        try{
            ComPtr<IFileDialog> dialog;
            winrt::check_hresult(controls->QueryInterface(IID_PPV_ARGS(&dialog)));
            ComPtr<IShellItem> folder;
            winrt::check_hresult(dialog->GetFolder(&folder));
            std::wstring path;
            winrt::check_hresult(FileSystemFolderPath(folder.Get(),path));
            winrt::check_hresult(dialog->Close(S_OK));
            destination=std::move(path);
            return S_OK;
        }catch(...){return winrt::to_hresult();}
    }
    HRESULT STDMETHODCALLTYPE OnFileOk(IFileDialog*) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnFolderChanging(IFileDialog*,IShellItem*) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnSelectionChange(IFileDialog*) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnShareViolation(IFileDialog*,IShellItem*,FDE_SHAREVIOLATION_RESPONSE* response) override {
        *response=FDESVR_DEFAULT;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnTypeChange(IFileDialog*) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnOverwrite(IFileDialog*,IShellItem*,FDE_OVERWRITE_RESPONSE* response) override {
        *response=FDEOR_DEFAULT;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnItemSelected(IFileDialogCustomize*,DWORD,DWORD) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnCheckButtonToggled(IFileDialogCustomize*,DWORD,BOOL) override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnControlActivating(IFileDialogCustomize*,DWORD) override {return S_OK;}
};
fs::path PickCopyFolder(){
    ComPtr<IFileOpenDialog> dialog;
    winrt::check_hresult(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)));
    DWORD options=0;
    winrt::check_hresult(dialog->GetOptions(&options));
    winrt::check_hresult(dialog->SetOptions(options|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST));
    dialog->SetTitle(L"画像のコピー先を選択");
    if(!app.lastDirectCopyFolder.empty()){
        ComPtr<IShellItem> previous;
        if(SUCCEEDED(SHCreateItemFromParsingName(app.lastDirectCopyFolder.c_str(),nullptr,IID_PPV_ARGS(&previous))))
            dialog->SetFolder(previous.Get());
    }
    ComPtr<IFileDialogCustomize> controls;
    winrt::check_hresult(dialog.As(&controls));
    winrt::check_hresult(controls->AddPushButton(CopyFolderEvents::UseCurrentFolder,L"表示中の場所にコピー"));
    auto events=Microsoft::WRL::Make<CopyFolderEvents>();
    if(!events)throw std::bad_alloc();
    DWORD cookie{};
    winrt::check_hresult(dialog->Advise(events.Get(),&cookie));
    const auto hr=dialog->Show(app.window);
    dialog->Unadvise(cookie);
    if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return {};
    winrt::check_hresult(hr);
    if(!events->destination.empty())return fs::path(events->destination);
    ComPtr<IShellItem> item;
    winrt::check_hresult(dialog->GetResult(&item));
    std::wstring path;
    winrt::check_hresult(FileSystemFolderPath(item.Get(),path));
    return fs::path(path);
}
std::wstring DefaultName(bool zip){SYSTEMTIME now{};GetLocalTime(&now);wchar_t value[64];swprintf_s(value,L"Export_%04u%02u%02u_%02u%02u%02u",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond);return value+std::wstring(zip?L".zip":L"");}
void StartExport(ExportMode mode,std::vector<std::wstring> files){
    if(busy||app.saving||app.backupBusy||app.batchLoading||app.folderPending)return;
    FlushSelectionUpdate();if(files.empty())files=SelectedFiles();if(files.empty())return;
    waitingForSave=false;SelectedImageCount();excludedFolders=app.selectedFolderCount;
    if(app.editing&&app.editorUi.Read().Changed()){
        TASKDIALOG_BUTTON buttons[]{{1,L"保存してエクスポート"},{2,L"保存済みの画像を複製"},{3,L"キャンセル"}};TASKDIALOGCONFIG c{sizeof(c)};c.hwndParent=app.window;c.pszWindowTitle=L"未保存の変更";c.pszMainInstruction=L"エクスポートする内容を選択してください。";c.pszContent=L"保存済みを選んでも、画面の未保存編集は破棄しません。";c.cButtons=3;c.pButtons=buttons;c.nDefaultButton=3;c.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION;int choice=3;TaskDialogIndirect(&c,&choice,nullptr,nullptr);
        if(choice==1){pendingSavedFiles=files;waitingForSave=true;app.afterSave=[mode]{auto saved=std::move(pendingSavedFiles);waitingForSave=false;StartExport(mode,std::move(saved));};StartSave();if(!app.saving){app.afterSave={};waitingForSave=false;}return;}if(choice!=2)return;
    }
    try{
        if(mode==ExportMode::Direct){
            auto destination=PickCopyFolder();
            if(destination.empty())return;
            OpenProgress(true);
            progress.count=files.size();
            copyPlanning=std::async(std::launch::async,[files=std::move(files),destination]{
                return directCopy::Prepare(files,destination);
            });
            busy=true;exitRequested=false;UpdateEditorControls();
            return;
        }
        const bool zip=mode==ExportMode::Archive;
        SevenZipOptions options;std::wstring secret;if(zip&&!PrepareSevenZip(options,secret))return;bool seven=zip&&options.enabled&&options.seven;
        ComPtr<IFileSaveDialog> dialog;winrt::check_hresult(CoCreateInstance(CLSID_FileSaveDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)));DWORD dialogOptions=0;winrt::check_hresult(dialog->GetOptions(&dialogOptions));winrt::check_hresult(dialog->SetOptions((dialogOptions|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST)&~FOS_OVERWRITEPROMPT));
        dialog->SetTitle(zip?(seven?L"7zの保存先と名前":L"ZIPの保存先と名前"):L"出力する親フォルダーと新規フォルダー名");auto name=DefaultName(zip);if(seven)name=fs::path(name).replace_extension(L".7z").wstring();dialog->SetFileName(name.c_str());if(zip){COMDLG_FILTERSPEC type{seven?L"7zファイル":L"ZIPファイル",seven?L"*.7z":L"*.zip"};dialog->SetFileTypes(1,&type);dialog->SetDefaultExtension(seven?L"7z":L"zip");}
        auto hr=dialog->Show(app.window);if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return;winrt::check_hresult(hr);ComPtr<IShellItem> item;winrt::check_hresult(dialog->GetResult(&item));PWSTR value=nullptr;winrt::check_hresult(item->GetDisplayName(SIGDN_FILESYSPATH,&value));fs::path destination(value);CoTaskMemFree(value);
        if(fs::exists(destination)){MessageBoxW(app.window,L"出力先は既に存在します。別名を指定してください。",L"エクスポート",MB_OK|MB_ICONINFORMATION);return;}
        OpenProgress();progress.total=progress.done=0;progress.files=0;progress.count=files.size();progress.cancel=false;progress.phase=0;busy=true;exitRequested=false;UpdateEditorControls();
        worker=std::async(std::launch::async,[files=std::move(files),destination,zip,options,secret]{return Export(files,destination,zip,progress,{},zip&&options.enabled?&options:nullptr,secret);});
    }catch(const winrt::hresult_error& e){busy=false;if(progressWindow)SendMessageW(progressWindow,WM_CLOSE,0,0);UpdateEditorControls();MessageBoxW(app.window,e.message().c_str(),L"エクスポート",MB_OK|MB_ICONERROR);}
    catch(const std::exception& e){busy=false;if(progressWindow)SendMessageW(progressWindow,WM_CLOSE,0,0);UpdateEditorControls();MessageBoxW(app.window,winrt::to_hstring(e.what()).c_str(),L"エクスポート",MB_OK|MB_ICONERROR);}
}
}

bool ImageExportBusy(){return busy;}
void ShowImageContextMenu(POINT point){
    FlushSelectionUpdate();auto files=SelectedFiles();auto menu=CreatePopupMenu(),choices=CreatePopupMenu();auto flags=MF_STRING|((files.empty()||busy||app.saving||app.backupBusy||app.batchLoading||app.folderPending)?MF_GRAYED:0);
    bool seven=false;UINT archiveFlags=flags;try{auto& options=GetSevenZipOptions();seven=options.enabled&&options.seven;}catch(...){archiveFlags|=MF_GRAYED;Counts(L"エクスポート設定を読み込めません。設定ファイルを確認してください。");}
    AppendMenuW(choices,archiveFlags,1,seven?L"7zファイル…":L"ZIPファイル…");AppendMenuW(choices,flags,2,L"フォルダー…");AppendMenuW(choices,flags,CopyCommand,L"フォルダーにコピー…");auto label=L"エクスポート（"+std::to_wstring(files.size())+L"枚）";AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(choices),label.c_str());
    // Snapshot command-to-database IDs; names and menu positions are not identifiers.
    constexpr int mylistFirst=1000;std::vector<mylist::List> mylists;auto registration=CreatePopupMenu();
    try{mylists=mylist::RegistrationLists();for(size_t i=0;i<mylists.size();++i){auto name=mylists[i].name;size_t at=0;while((at=name.find(L'&',at))!=name.npos){name.insert(at,L"&");at+=2;}for(auto& ch:name)if(ch==L'\t'||ch==L'\r'||ch==L'\n')ch=L' ';AppendMenuW(registration,flags,mylistFirst+i,name.c_str());}if(mylists.empty())AppendMenuW(registration,MF_STRING|MF_GRAYED,0,L"作成済みのリストはありません");}
    catch(const std::exception&){AppendMenuW(registration,MF_STRING|MF_GRAYED,0,L"リスト一覧を読み込めません");}
    AppendMenuW(menu,MF_POPUP|((flags&MF_GRAYED)?MF_GRAYED:0),reinterpret_cast<UINT_PTR>(registration),L"マイリストに登録");
    AppendMenuW(menu,flags,51,L"新しいリスト…");AppendMenuW(menu,MF_STRING,50,L"マイリスト管理…");
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);auto singleFlags=MF_STRING|((files.size()==1&&SingleImageReady())?0:MF_GRAYED);
    constexpr int playFolder=54,playFolderSettings=55;
    const bool folderView=!app.mylistView&&!GuiShellManaging()&&!app.folderPending&&!app.folder.empty();
    if(folderView){
        auto playFlags=MF_STRING|((app.files.size()==app.directories.size()||app.searching||app.sorting)?MF_GRAYED:0);
        AppendMenuW(menu,playFlags,playFolder,L"スライドショウ");
        AppendMenuW(menu,MF_STRING,playFolderSettings,L"スライドショウ設定…");
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    }
    AppendMenuW(menu,singleFlags,SetBackground,L"背景に設定");AppendMenuW(menu,singleFlags,OpenExplorer,L"エクスプローラーで開く");
    int action=0;
#ifdef KUNI_ENABLE_TESTS
if(menuFixture){try{action=menuFixture(menu);}catch(...){menuFixtureError=std::current_exception();}}else if(app.settings.filename()!=L"ui-settings.json")
#endif
action=TrackUiMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,point.x,point.y,app.window,nullptr);DestroyMenu(menu);
    if(action==1||action==2||action==CopyCommand)
        StartExport(action==CopyCommand?ExportMode::Direct:action==1?ExportMode::Archive:ExportMode::Folder,std::move(files));
    else if(action==50||action==51||(action>=mylistFirst&&size_t(action-mylistFirst)<mylists.size())){try{if(action>=mylistFirst)mylist::RegisterSelected(app.window,mylists[size_t(action-mylistFirst)].id,files);else mylist::Show(app.window,files,{},action==51);}catch(const std::exception& e){MessageBoxW(app.window,winrt::to_hstring(e.what()).c_str(),L"マイリスト",MB_OK|MB_ICONERROR);}}else if(action==playFolder||action==playFolderSettings){
        try{
            if(action==playFolderSettings)mylist::FolderSlideshowSettings(app.window);
            else mylist::StartFolderSlideshow(app.window,files.empty()?VisibleImages():files);
        }catch(const std::exception& e){
            MessageBoxW(app.window,winrt::to_hstring(e.what()).c_str(),L"スライドショウ",MB_OK|MB_ICONERROR);
        }catch(...){MessageBoxW(app.window,L"スライドショウを開始できません。",L"スライドショウ",MB_OK|MB_ICONERROR);}
    }else RunImageAction(action,files);
}
void PollImageExport(){
    if(!busy)return;
    ExportResult result;
    if(copyPlanning.valid()){
        if(copyPlanning.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        try{
            auto plan=copyPlanning.get();
            auto choice=directCopy::Choice::Cancel;
            if(!exitRequested){
                if(plan.collisions)ShowWindow(progressWindow,SW_HIDE);
                choice=plan.collisions?directCopy::Confirm(plan.collisions):directCopy::Choice::Skip;
                if(plan.collisions)ShowWindow(progressWindow,SW_SHOWNOACTIVATE);
            }
            if(choice==directCopy::Choice::Cancel||exitRequested){
                busy=false;UpdateEditorControls();
                SendMessageW(progressWindow,WM_CLOSE,0,0);
                if(exitRequested){exitRequested=false;PostMessageW(app.window,WM_CLOSE,0,0);}
                return;
            }
            worker=std::async(std::launch::async,[plan=std::move(plan),choice]() mutable{
                return directCopy::Run(std::move(plan),choice,progress);
            });
            return;
        }catch(const winrt::hresult_error& e){result.message=e.message().c_str();}
        catch(const std::exception& e){result.message=winrt::to_hstring(e.what()).c_str();}
        ShowWindow(progressWindow,SW_SHOWNOACTIVATE);
        result.message=L"コピーを開始できませんでした。\r\n"+result.message;
    }
    if(result.message.empty()){
    auto count=progress.count.load(),files=progress.files.load();auto total=progress.total.load(),done=progress.done.load();auto label=std::to_wstring(files)+L" / "+std::to_wstring(count)+L"枚（コピー・検証）"+(excludedFolders?L" / フォルダー "+std::to_wstring(excludedFolders)+L"件除外":L"")+L"\r\n"+std::to_wstring(done/1024)+L" / "+std::to_wstring(total/1024)+L" KiB";auto phase=progress.phase.load();if(phase)label=(phase==1?L"7-Zipで圧縮しています…":L"7-Zipの格納内容を検証しています…")+std::wstring(L"\r\n")+label;SetDlgItemTextW(progressWindow,100,label.c_str());auto bar=GetDlgItem(progressWindow,101);auto style=GetWindowLongPtrW(bar,GWL_STYLE);SetWindowLongPtrW(bar,GWL_STYLE,phase?style|PBS_MARQUEE:style&~PBS_MARQUEE);SendMessageW(bar,PBM_SETMARQUEE,phase?TRUE:FALSE,30);SendDlgItemMessageW(progressWindow,101,PBM_SETPOS,total?WPARAM(done*100/total):0,0);
    if(!worker.valid()||worker.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        try{result=worker.get();}
        catch(const winrt::hresult_error& e){result.message=e.message().c_str();}
        catch(const std::exception& e){result.message=winrt::to_hstring(e.what()).c_str();}
        catch(...){result.message=L"エクスポート処理が異常終了しました。";}
    }
    busy=false;UpdateEditorControls();
    completed=(result.success||result.committed)?result.destination:fs::path{};
    if(direct){
        if(result.committed){
            app.lastDirectCopyFolder=result.destination.wstring();
            if(!SaveSettings(false))result.message+=L"\r\n次回のコピー先を設定ファイルに保存できませんでした。";
        }
        ShowWindow(GetDlgItem(progressWindow,100),SW_HIDE);
        ShowWindow(GetDlgItem(progressWindow,101),SW_HIDE);
        SetDlgItemTextW(progressWindow,103,result.message.c_str());
        ShowWindow(GetDlgItem(progressWindow,103),SW_SHOW);
        ShowWindow(GetDlgItem(progressWindow,IDCANCEL),SW_SHOW);
        EnableMenuItem(GetSystemMenu(progressWindow,FALSE),SC_CLOSE,MF_BYCOMMAND|MF_ENABLED);
        DrawMenuBar(progressWindow);
    }else SetDlgItemTextW(progressWindow,100,result.message.c_str());
    SetDlgItemTextW(progressWindow,IDCANCEL,L"閉じる");
    EnableWindow(GetDlgItem(progressWindow,IDCANCEL),TRUE);
    EnableWindow(GetDlgItem(progressWindow,102),!completed.empty());
    Counts(direct?result.message.substr(0,result.message.find(L"\r\n")):result.message);
    if(exitRequested){exitRequested=false;SendMessageW(app.window,WM_CLOSE,0,0);}
}
bool CloseImageExport(){
    if(!busy)return true;
    if(direct){
        exitRequested=true;
        Counts(L"コピー処理が完了してから終了します。");
        return false;
    }
    if(MessageBoxW(app.window,L"エクスポートを中止して終了しますか？",L"処理中",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)return false;progress.cancel=true;exitRequested=true;return false;
}

void ImageExportSaved(const std::wstring& source,const std::wstring& destination){if(waitingForSave)for(auto& path:pendingSavedFiles)if(Same(path,source))path=destination;}
bool ImageExportDialogMessage(MSG* message){return progressWindow&&(message->hwnd==progressWindow||IsChild(progressWindow,message->hwnd))&&IsDialogMessageW(progressWindow,message);}

#ifdef KUNI_ENABLE_TESTS
#include "Tests/ImageExportTests.inl"
#endif
