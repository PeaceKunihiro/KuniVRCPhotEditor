#include "ViewerRuntime.h"
#include "PhotosLauncher.h"
#include "AppStorage.h"
#include <shlwapi.h>
#include <winrt/Windows.Storage.Search.h>
#pragma comment(lib,"shlwapi.lib")
bool IsPhotosId(const std::wstring& id) {
    const std::wstring family = L"Microsoft.Windows.Photos_8wekyb3d8bbwe!";
    return id.size() > family.size() && _wcsnicmp(id.c_str(), family.c_str(), family.size()) == 0;
}
HRESULT FindPhotosAppId(std::wstring& id) {
    ComPtr<IShellItem> apps;
    auto hr = SHCreateItemInKnownFolder(FOLDERID_AppsFolder, 0, nullptr, IID_PPV_ARGS(&apps));
    if (FAILED(hr)) return hr;
    ComPtr<IEnumShellItems> items;
    hr = apps->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&items));
    if (FAILED(hr)) return hr;
    for (;;) {
        ComPtr<IShellItem> item; ULONG fetched = 0;
        hr = items->Next(1, &item, &fetched);
        if (hr != S_OK) return FAILED(hr) ? hr : HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        ComPtr<IShellItem2> properties;
        if (FAILED(item.As(&properties))) continue;
        PWSTR value = nullptr;
        if (SUCCEEDED(properties->GetString(PKEY_AppUserModel_ID, &value))) {
            std::wstring candidate(value); CoTaskMemFree(value);
            if (IsPhotosId(candidate)) { id = candidate; return S_OK; }
        }
    }
}
HRESULT ActivatePhotos(const std::wstring& path, std::wstring& detail, HRESULT (*findApp)(std::wstring&)) {
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return HRESULT_FROM_WIN32(GetLastError());
    if (attributes & FILE_ATTRIBUTE_DIRECTORY) return E_INVALIDARG;
    std::wstring id;
    auto hr = findApp(id);
    if (FAILED(hr)) { detail = L"Windowsフォトを検出できません。Microsoftフォトのインストール状態を確認してください。\r\n"; return hr; }
    try {
        // Await on the MTA worker. The package target does not change associations.
        auto file = winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(path).get();
        winrt::Windows::System::LauncherOptions options;
        options.TargetApplicationPackageFamilyName(id.substr(0, id.find(L'!')));
        options.DisplayApplicationPicker(false);
        try{auto folder=file.GetParentAsync().get();if(folder){winrt::Windows::Storage::Search::QueryOptions query;query.FolderDepth(winrt::Windows::Storage::Search::FolderDepth::Shallow);for(auto extension:{L".png",L".jpg",L".jpeg",L".webp"})query.FileTypeFilter().Append(extension);options.NeighboringFilesQuery(folder.CreateFileQueryWithOptions(query));}}catch(const winrt::hresult_error&){/* Single-file launch remains available. */}
        return winrt::Windows::System::Launcher::LaunchFileAsync(file, options).get() ? S_OK : E_FAIL;
    } catch (const winrt::hresult_error& error) { return error.code(); }
}

namespace {
HRESULT FileStatus(const std::wstring& path){
    auto a=GetFileAttributesW(path.c_str());
    if(a==INVALID_FILE_ATTRIBUTES)return HRESULT_FROM_WIN32(GetLastError());
    return a&FILE_ATTRIBUTE_DIRECTORY?E_INVALIDARG:S_OK;
}
bool ValidExecutable(const std::wstring& path){
    if(path.empty()||path.size()>32700||path.find_first_of(L"\r\n\"")!=std::wstring::npos||path.find(L'\0')!=std::wstring::npos)return false;
    return fs::path(path).is_absolute()&&Same(fs::path(path).extension().wstring(),L".exe")&&SUCCEEDED(FileStatus(path));
}
std::wstring QuoteViewerArgument(const std::wstring& value){
    std::wstring quoted=L"\"";size_t slashes=0;
    for(wchar_t c:value){if(c==L'\\'){++slashes;continue;}quoted.append(slashes*(c==L'\"'?2:1),L'\\');slashes=0;if(c==L'\"')quoted+=L'\\';quoted+=c;}
    quoted.append(slashes*2,L'\\');return quoted+L"\"";
}
HRESULT LaunchAssociatedImage(const std::wstring& path){
    auto extension=fs::path(path).extension().wstring();DWORD count=0;
    auto hr=AssocQueryStringW(ASSOCF_NONE,ASSOCSTR_PROGID,extension.c_str(),nullptr,nullptr,&count);
    if(FAILED(hr)||!count||count>32768)return FAILED(hr)?hr:HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);
    std::vector<wchar_t> association(count);
    hr=AssocQueryStringW(ASSOCF_NONE,ASSOCSTR_PROGID,extension.c_str(),nullptr,association.data(),&count);
    if(FAILED(hr)||!association[0])return FAILED(hr)?hr:HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);
    SHELLEXECUTEINFOW open{sizeof(open)};open.fMask=SEE_MASK_FLAG_NO_UI|SEE_MASK_NOASYNC;open.lpVerb=L"open";open.lpFile=path.c_str();open.nShow=SW_SHOWNORMAL;
    if(ShellExecuteExW(&open))return S_OK;auto error=GetLastError();return error?HRESULT_FROM_WIN32(error):E_FAIL;
}
HRESULT LaunchViewerExecutable(const std::wstring& executable,const std::wstring& path){
    if(!ValidExecutable(executable))return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    auto command=ImageViewerCommandLine(executable,path);
    if(command.size()>=32767)return E_INVALIDARG;
    auto directory=fs::path(executable).parent_path().wstring();STARTUPINFOW startup{sizeof(startup)};PROCESS_INFORMATION process{};
    if(!CreateProcessW(executable.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,directory.c_str(),&startup,&process))return HRESULT_FROM_WIN32(GetLastError());
    CloseHandle(process.hThread);CloseHandle(process.hProcess);return S_OK;
}
}
std::wstring ImageViewerCommandLine(const std::wstring& executable,const std::wstring& path){return QuoteViewerArgument(executable)+L" "+QuoteViewerArgument(path);}
std::wstring ReadImageViewerExecutable(const fs::path& root){
    bool legacy=false;auto text=ReadSettingsSection(root,L"imageViewer",L"",legacy);if(text.empty())return {};
    auto object=JsonObject::Parse(winrt::to_hstring(text));if(object.GetNamedNumber(L"version",1)!=1)throw std::runtime_error("画像アプリ設定の形式に対応していません。");
    auto value=std::wstring(object.GetNamedString(L"executable",L""));
    if(value.size()>32700||value.find(L'\0')!=std::wstring::npos)throw std::runtime_error("画像アプリのEXE設定が不正です。");
    return value;
}
void SaveImageViewerExecutable(const fs::path& root,const std::wstring& executable){
    if(!executable.empty()&&!ValidExecutable(executable))throw std::runtime_error("存在するEXEのフルパスを指定してください。");
    JsonObject object;object.Insert(L"version",JsonValue::CreateNumberValue(1));object.Insert(L"executable",JsonValue::CreateStringValue(executable));
    WriteSettingsSection(root,L"imageViewer",winrt::to_string(object.Stringify()));
}
ImageViewerLaunch LaunchImageViewer(const std::wstring& path,const std::wstring& executable,bool exeOnly,const ImageViewerHooks* hooks){
    ImageViewerLaunch result;result.status=FileStatus(path);
    if(FAILED(result.status)){result.detail=L"画像ファイルを確認できません。\r\n"+ErrorText(result.status);return result;}
    auto failure=[&](const wchar_t* stage,HRESULT hr){result.status=hr;result.stage=stage;result.detail+=std::wstring(stage)+L": "+ErrorText(hr)+L"\r\n";return hr==HRESULT_FROM_WIN32(ERROR_CANCELLED);};
    if(!exeOnly){
        std::wstring detail;auto hr=hooks?hooks->photos(path,detail):ActivatePhotos(path,detail);
        if(SUCCEEDED(hr)){result.status=hr;result.stage=L"Windowsフォト";return result;}
        if(failure(L"Windowsフォト",hr)){result.stage=L"中止";return result;}
        hr=hooks?hooks->associated(path):LaunchAssociatedImage(path);
        if(SUCCEEDED(hr)){result.status=hr;result.stage=L"既定の画像アプリ";return result;}
        if(failure(L"既定の画像アプリ",hr)){result.stage=L"中止";return result;}
    }
    if(!executable.empty()){
        auto hr=hooks?hooks->executable(executable,path):LaunchViewerExecutable(executable,path);
        if(SUCCEEDED(hr)){result.status=hr;result.stage=L"指定したEXE";return result;}
        if(failure(L"指定したEXE",hr)){result.stage=L"中止";return result;}
    }else{result.status=HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);result.detail+=L"第三段階のEXEが未指定です。";}
    result.chooseExecutable=true;return result;
}
namespace {
enum {ViewerExplanation=7800,ViewerExeLabel,ViewerExe,ViewerBrowse,ViewerClear};
struct ViewerDialog {std::wstring executable,failure;std::function<void(HWND)> inspect;fs::path root;};
void LayoutViewerDialog(HWND h){
    RECT r{};GetClientRect(h,&r);int row=UiControlHeight(),width=std::max(1L,r.right-24),footer=r.bottom-row-12;
    MoveWindow(GetDlgItem(h,ViewerExplanation),12,12,width,std::max(row*3,footer-row*2-40),TRUE);
    int label=footer-row*2-24;MoveWindow(GetDlgItem(h,ViewerExeLabel),12,label,width,row,TRUE);
    MoveWindow(GetDlgItem(h,ViewerExe),12,label+row+4,std::max(1,width-102),row,TRUE);
    MoveWindow(GetDlgItem(h,ViewerBrowse),r.right-102,label+row+4,90,row,TRUE);
    MoveWindow(GetDlgItem(h,ViewerClear),12,footer,96,row,TRUE);
    MoveWindow(GetDlgItem(h,IDOK),r.right-224,footer,100,row,TRUE);MoveWindow(GetDlgItem(h,IDCANCEL),r.right-112,footer,100,row,TRUE);
}
INT_PTR CALLBACK ViewerDialogProc(HWND h,UINT m,WPARAM w,LPARAM l){
    auto d=reinterpret_cast<ViewerDialog*>(GetWindowLongPtrW(h,DWLP_USER));
    try{
        if(m==WM_INITDIALOG){d=reinterpret_cast<ViewerDialog*>(l);SetWindowLongPtrW(h,DWLP_USER,l);SetWindowTextW(h,L"画像アプリ起動設定");
            auto add=[&](const wchar_t* cls,const wchar_t* text,int id,DWORD style=0){auto c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);};
            auto info=std::wstring(L"Windowsフォト → 画像形式の既定アプリ → 指定EXE の順に開きます。起動要求が成功した時点で終了します。\r\nEXEには画像のフルパスを1つの引数として渡します。関連付けは変更しません。");
            if(!d->failure.empty())info+=L"\r\n\r\n画像を開けませんでした。EXEを指定して［適用］で再試行できます。\r\n"+d->failure;
            add(L"EDIT",info.c_str(),ViewerExplanation,ES_MULTILINE|ES_READONLY|WS_VSCROLL|WS_BORDER|WS_TABSTOP);
            add(L"STATIC",L"第三段階で使うEXE（空欄は未指定）",ViewerExeLabel);
            add(L"EDIT",d->executable.c_str(),ViewerExe,WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP);SendDlgItemMessageW(h,ViewerExe,EM_SETLIMITTEXT,32700,0);
            add(L"BUTTON",L"参照…",ViewerBrowse,WS_TABSTOP);add(L"BUTTON",L"解除",ViewerClear,WS_TABSTOP);
            add(L"BUTTON",L"適用",IDOK,BS_DEFPUSHBUTTON|WS_TABSTOP);add(L"BUTTON",L"閉じる",IDCANCEL,WS_TABSTOP);
            SetWindowPos(h,nullptr,0,0,640,std::max(360,6*UiControlHeight()+120),SWP_NOMOVE|SWP_NOZORDER);ApplyDialogTheme(h);LayoutViewerDialog(h);if(d->inspect)d->inspect(h);return TRUE;
        }
        if(!d)return FALSE;
        if(m==WM_SIZE){LayoutViewerDialog(h);return TRUE;}
        if(m==WM_GETMINMAXINFO){reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={480,std::max(320,6*UiControlHeight()+100)};return TRUE;}
        if(m==WM_CLOSE||(m==WM_COMMAND&&LOWORD(w)==IDCANCEL)){EndDialog(h,IDCANCEL);return TRUE;}
        if(m==WM_COMMAND){auto id=LOWORD(w);
            if(id==ViewerClear){SetDlgItemTextW(h,ViewerExe,L"");return TRUE;}
            if(id==ViewerBrowse){ComPtr<IFileOpenDialog> picker;winrt::check_hresult(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker)));picker->SetOptions(FOS_FORCEFILESYSTEM|FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST);COMDLG_FILTERSPEC filter{L"実行ファイル（*.exe）",L"*.exe"};picker->SetFileTypes(1,&filter);auto hr=picker->Show(h);if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return TRUE;winrt::check_hresult(hr);ComPtr<IShellItem> item;winrt::check_hresult(picker->GetResult(&item));PWSTR path=nullptr;winrt::check_hresult(item->GetDisplayName(SIGDN_FILESYSPATH,&path));std::wstring value(path);CoTaskMemFree(path);SetDlgItemTextW(h,ViewerExe,value.c_str());return TRUE;}
            if(id==IDOK){auto executable=Text(GetDlgItem(h,ViewerExe));SaveImageViewerExecutable(d->root,executable);d->executable=executable;EndDialog(h,IDOK);return TRUE;}
        }
        if(m==WM_NOTIFY&&reinterpret_cast<NMHDR*>(l)->code==NM_CUSTOMDRAW){SetWindowLongPtrW(h,DWLP_MSGRESULT,ThemeNotify(reinterpret_cast<NMHDR*>(l)));return TRUE;}
        if(m==WM_DRAWITEM&&ThemeDrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(l)))return TRUE;
        if(m==WM_CTLCOLORSTATIC||m==WM_CTLCOLOREDIT||m==WM_CTLCOLORBTN)return ThemeControlColor(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));
        if(m==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);FillRect(reinterpret_cast<HDC>(w),&r,ThemeBrush());return TRUE;}
    }catch(const winrt::hresult_error& e){MessageBoxW(h,e.message().c_str(),L"画像アプリ設定エラー",MB_OK|MB_ICONWARNING);}catch(const std::exception& e){MessageBoxW(h,winrt::to_hstring(e.what()).c_str(),L"画像アプリ設定エラー",MB_OK|MB_ICONWARNING);}
    return FALSE;
}
}
bool ShowImageViewerSettings(const std::wstring& failure,const std::function<void(HWND)>& inspect,const fs::path& root){
    try{auto folder=root.empty()?AppDirectory():root;ViewerDialog d{ReadImageViewerExecutable(folder),failure,inspect,folder};struct Template{DLGTEMPLATE dialog;WORD menu,cls,title;} t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|DS_MODALFRAME|DS_CENTER,0,0,0,0,480,260},0,0,0};return DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.dialog,app.window,ViewerDialogProc,reinterpret_cast<LPARAM>(&d))==IDOK;}
    catch(const winrt::hresult_error& e){MessageBoxW(app.window,e.message().c_str(),L"画像アプリ設定エラー",MB_OK|MB_ICONWARNING);}catch(const std::exception& e){MessageBoxW(app.window,winrt::to_hstring(e.what()).c_str(),L"画像アプリ設定エラー",MB_OK|MB_ICONWARNING);}return false;
}
void FinishImageViewerRequest(const std::wstring& path,const std::wstring& error,bool chooseExecutable){
    if(app.closing)return;
    if(!chooseExecutable){MessageBoxW(app.window,(path+L"\r\n\r\n"+error).c_str(),L"画像アプリ起動エラー",MB_OK|MB_ICONWARNING);return;}
    if(!ShowImageViewerSettings(path+L"\r\n"+error))return;
    try{auto executable=ReadImageViewerExecutable(AppDirectory());if(executable.empty()){Counts(L"EXE未指定のため画像の呼び出しを中止しました。");return;}
        Job job{JobKind::LaunchViewer,app.generation,0,-1,path,L"exe-only"};job.destination=executable;Queue(std::move(job),true);Counts(L"指定EXEへ画像を渡しています…");}
    catch(const std::exception& e){MessageBoxW(app.window,winrt::to_hstring(e.what()).c_str(),L"画像アプリ設定エラー",MB_OK|MB_ICONWARNING);}catch(const winrt::hresult_error& e){MessageBoxW(app.window,e.message().c_str(),L"画像アプリ設定エラー",MB_OK|MB_ICONWARNING);}
}
void RequestPhotos(int index){
    if(index<0||index>=static_cast<int>(app.files.size())||IsFolderItem(index))return;
    if(app.editing&&app.editorUi.Read().Changed())MessageBoxW(app.window,L"Windowsフォトへ渡すのは保存済み画像です。未保存の編集内容は反映されません。",L"未保存の変更",MB_OK|MB_ICONINFORMATION);
    Counts(L"画像アプリを呼び出しています…");
    if(app.photosRequest)app.photosRequest(app.files[index]);else{Job job{JobKind::LaunchViewer,app.generation,0,index,app.files[index],L""};try{job.destination=ReadImageViewerExecutable(AppDirectory());}catch(...){Counts(L"指定EXE設定を読み込めません。Windowsフォトと既定アプリで試行します。");}Queue(std::move(job),true);}
}
void LaunchSelectedPhotos(){FlushSelectionUpdate();RequestPhotos(app.selected);}

