#include "ViewerRuntime.h"
#include "PhotosLauncher.h"
#include "AppStorage.h"
void RunImageViewerLaunchTests(const fs::path& directory,std::ostream& report){
    auto check=[&](bool value,const char* message){if(!value)throw std::runtime_error(message);report<<"PASS: "<<message<<std::endl;};
    auto root=directory/(L"image-viewer-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));fs::create_directories(root/L"Data");
    auto image=(root/L"日本語 & space.png").wstring();{std::ofstream file(fs::path(image),std::ios::binary);file<<"unchanged image";}
    wchar_t module[32768]{};check(GetModuleFileNameW(nullptr,module,ARRAYSIZE(module))!=0,"test executable is available");std::wstring exe=module;
    std::wstring order;HRESULT p=S_OK,d=S_OK,e=S_OK;
    ImageViewerHooks hooks{[&](const std::wstring& path,std::wstring&){check(path==image,"Photos receives exact clicked path");order+=L'P';return p;},[&](const std::wstring& path){check(path==image,"association receives exact clicked path");order+=L'D';return d;},[&](const std::wstring& program,const std::wstring& path){check(program==exe&&path==image,"EXE receives saved executable and exact image path");order+=L'E';return e;}};
    auto result=LaunchImageViewer(image,exe,false,&hooks);check(SUCCEEDED(result.status)&&order==L"P"&&!result.chooseExecutable,"Photos success prevents all later launches");
    order.clear();p=HRESULT_FROM_WIN32(ERROR_NOT_FOUND);result=LaunchImageViewer(image,exe,false,&hooks);check(SUCCEEDED(result.status)&&order==L"PD","missing Photos uses default association only");
    order.clear();p=E_FAIL;d=HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);result=LaunchImageViewer(image,exe,false,&hooks);check(SUCCEEDED(result.status)&&order==L"PDE","Photos activation failure and missing association use saved EXE");
    order.clear();result=LaunchImageViewer(image,L"",false,&hooks);check(FAILED(result.status)&&result.chooseExecutable&&order==L"PD","missing third stage requests EXE selection");
    order.clear();e=HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);result=LaunchImageViewer(image,exe,false,&hooks);check(FAILED(result.status)&&result.chooseExecutable&&order==L"PDE"&&result.detail.find(L"既定")!=std::wstring::npos,"stale executable requests replacement and retains stage errors");
    order.clear();e=S_OK;result=LaunchImageViewer(image,exe,true,&hooks);check(SUCCEEDED(result.status)&&order==L"E","retry after EXE selection skips already attempted stages");
    order.clear();p=HRESULT_FROM_WIN32(ERROR_CANCELLED);result=LaunchImageViewer(image,exe,false,&hooks);check(FAILED(result.status)&&!result.chooseExecutable&&order==L"P","user cancellation does not trigger another application");
    order.clear();result=LaunchImageViewer((root/L"missing.png").wstring(),exe,false,&hooks);check(FAILED(result.status)&&!result.chooseExecutable&&order.empty(),"missing image never triggers a fallback");
    result=LaunchImageViewer(root.wstring(),exe,false,&hooks);check(FAILED(result.status)&&order.empty(),"directory is not passed to an image app");
    auto command=ImageViewerCommandLine(L"C:\\Program Files\\Image Viewer\\viewer.exe",image);int count=0;auto arguments=CommandLineToArgvW(command.c_str(),&count);bool correct=arguments&&count==2&&std::wstring(arguments[1])==image;LocalFree(arguments);check(correct,"spaces Japanese and ampersand remain one image argument");
    ViewerSettings settings;settings.cacheMB=500;settings.diskCacheMiB=8192;WriteViewerSettingsFile(root/L"Data"/L"settings.json",SerializeViewerSettings(settings));
    check(ReadImageViewerExecutable(root).empty(),"old settings without imageViewer start with no EXE");SaveImageViewerExecutable(root,exe);check(ReadImageViewerExecutable(root)==exe,"EXE survives settings save and reload");
    WriteViewerSettingsFile(root/L"Data"/L"settings.json",SerializeViewerSettings(settings));check(ReadImageViewerExecutable(root)==exe,"normal viewer save preserves the new section");
    {std::ifstream file(root/L"Data"/L"settings.json",std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(file)),{});auto restored=ParseViewerSettings(bytes);check(restored.cacheMB==500&&restored.diskCacheMiB==8192,"EXE settings preserve other saved preferences");}
    bool rejected=false;try{SaveImageViewerExecutable(root,L"missing.exe");}catch(...){rejected=true;}check(rejected&&ReadImageViewerExecutable(root)==exe,"invalid EXE cannot replace saved configuration");
    std::exception_ptr uiError;auto inspected=[&](HWND h,bool apply){try{
        check(Text(GetDlgItem(h,7802))==exe,"dialog restores saved EXE");SetWindowPos(h,nullptr,0,0,480,320,SWP_NOMOVE|SWP_NOZORDER);RECT edit{},browse{};GetWindowRect(GetDlgItem(h,7802),&edit);GetWindowRect(GetDlgItem(h,7803),&browse);check(edit.right<=browse.left&&edit.bottom<=browse.bottom,"resized dialog separates path and browse button");
        SetDlgItemTextW(h,7802,L"");SendMessageW(h,WM_COMMAND,apply?IDOK:IDCANCEL,0);
    }catch(...){uiError=std::current_exception();EndDialog(h,IDCANCEL);}};
    ShowImageViewerSettings(L"段階呼び出しの試験",[&](HWND h){inspected(h,false);},root);if(uiError)std::rethrow_exception(uiError);check(ReadImageViewerExecutable(root)==exe,"closing dialog discards unsaved changes");
    auto oldTheme=app.darkTheme;app.darkTheme=true;ShowImageViewerSettings(L"",[&](HWND h){inspected(h,true);},root);app.darkTheme=oldTheme;if(uiError)std::rethrow_exception(uiError);check(ReadImageViewerExecutable(root).empty(),"apply clears EXE in themed dialog");
    check(fs::file_size(image)==15,"launch tests leave original fixture unchanged");
    report<<"INFO: routing uses injected launch results; installed apps and associations were not changed or launched.\n";
}
