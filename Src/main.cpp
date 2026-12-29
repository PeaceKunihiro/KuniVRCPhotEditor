int DiskOptionsTest();
int DiskStartupTest();
int BrowserLayoutTest();
#include "UpdateChecker.h"
#include "SelfUpdate.h"
#include "ImageExport.h"
#include "CacheExchange.h"
#include "MyList.h"
#include "Performance.h"
#include "AppVersion.h"
#include "ViewerRuntime.h"
#include "PhotosLauncher.h"
#include "resource.h"
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
void RunThumbnailPerformanceTests(const fs::path&,std::ostream&);
void RunImageDecodeTests(const fs::path&,std::ostream&);
void RunCacheCapacityTests(const fs::path&,std::ostream&);
void RunDiskIndexTests(const fs::path&,std::ostream&);
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR command, int show) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    INITCOMMONCONTROLSEX controls{ sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES }; InitCommonControlsEx(&controls);
    if(!LoadLibraryW(L"Msftedit.dll"))return 1;
    int decoderResult=0;if(mylist::DispatchDecoder(command,decoderResult)){winrt::uninit_apartment();return decoderResult;}
    int updateResult=0;if(DispatchSelfUpdate(command,updateResult)){winrt::uninit_apartment();return updateResult;}
    if(std::wstring(command)==L"--disk-index-test"){
        wchar_t exe[32768]{};
        if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)))return 1;
        const auto root=fs::path(exe).parent_path()/L"self-test-data";
        fs::create_directories(root);
        std::ofstream report(root/L"disk-index-result.txt");
        int code=0;
        try{RunDiskIndexTests(root,report);report<<"ALL PASSED\n";}
        catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';code=1;}
        catch(const winrt::hresult_error& e){report<<"FAIL: "<<winrt::to_string(e.message())<<'\n';code=1;}
        winrt::uninit_apartment();
        return code;
    }
    if(std::wstring(command)==L"--stage3-journal-test"){
        wchar_t executable[32768]{};
        if(!GetModuleFileNameW(nullptr,executable,ARRAYSIZE(executable)))return 1;
        auto root=fs::path(executable).parent_path()/L"self-test-data"/
            (L"stage3-journal-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
        fs::create_directories(root);
        std::ofstream report(root/L"stage3-journal-result.txt");
        int code=0;
        try{stage3::RunJournalTests(root,report);report<<"ALL PASSED"<<std::endl;}
        catch(const std::exception& error){report<<"FAIL: "<<error.what()<<std::endl;code=1;}
        catch(const winrt::hresult_error& error){report<<"FAIL: "<<winrt::to_string(error.message())<<std::endl;code=1;}
        winrt::uninit_apartment();
        return code;
    }
    if(std::wstring(command)==L"--image-viewer-launch-test"){wchar_t exe[32768]{};if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)))return 1;auto root=fs::path(exe).parent_path()/L"self-test-data";fs::create_directories(root);std::ofstream report(root/L"image-viewer-launch-result.txt");int code=0;try{RunImageViewerLaunchTests(root,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}winrt::uninit_apartment();return code;}
    if(std::wstring(command)==L"--cache-capacity-test"){wchar_t exe[32768]{};if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)))return 1;auto root=fs::path(exe).parent_path()/L"self-test-data";fs::create_directories(root);std::ofstream report(root/L"cache-capacity-result.txt");int code=0;try{RunCacheCapacityTests(root,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}winrt::uninit_apartment();return code;}
    if(std::wstring(command)==L"--image-decode-test"){wchar_t exe[32768]{};if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)))return 1;auto root=fs::path(exe).parent_path()/L"self-test-data";fs::create_directories(root);std::ofstream report(root/L"image-decode-result.txt");int code=0;try{RunImageDecodeTests(root,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}winrt::uninit_apartment();return code;}
    if(std::wstring(command)==L"--thumbnail-cache-test"){wchar_t executable[32768]{};if(!GetModuleFileNameW(nullptr,executable,ARRAYSIZE(executable)))return 1;auto folder=fs::path(executable).parent_path()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"thumbnail-cache-result.txt");int code=0;try{RunThumbnailPerformanceTests(folder,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& error){report<<"FAIL: "<<error.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}winrt::uninit_apartment();return code;}
    if(std::wstring(command)==L"--cache-exchange-test"){wchar_t executable[32768]{};if(!GetModuleFileNameW(nullptr,executable,ARRAYSIZE(executable)))return 1;auto folder=fs::path(executable).parent_path()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"cache-exchange-result.txt");int code=0;try{RunCacheExchangeTests(folder,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& error){report<<"FAIL: "<<error.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}winrt::uninit_apartment();return code;}
    if(std::wstring(command)==L"--mylist-test"){wchar_t executable[32768]{};if(!GetModuleFileNameW(nullptr,executable,ARRAYSIZE(executable)))return 1;auto folder=fs::path(executable).parent_path()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"mylist-result.txt");int code=0;try{mylist::RunTests(folder,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}winrt::uninit_apartment();return code;}
    if(std::wstring(command)==L"--performance-test"){wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe));auto root=fs::path(exe).parent_path()/L"self-test-data";fs::create_directories(root);std::ofstream report(root/L"performance-result.txt");int code=0;try{perf::RunTests(root,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected error"<<std::endl;code=1;}winrt::uninit_apartment();return code;}
    bool diskStartupTest=std::wstring(command)==L"--disk-startup-test";
    bool thumbnailRecoveryTest=std::wstring(command)==L"--thumbnail-recovery-test";
    bool folderRefreshTest=std::wstring(command)==L"--folder-refresh-test";
    bool viewerPolishTest=std::wstring(command)==L"--thumbnail-limit-test"||std::wstring(command)==L"--display-reuse-test"||std::wstring(command)==L"--splitter-redraw-test"||std::wstring(command)==L"--viewer-polish-test"||std::wstring(command)==L"--grid-caption-test"||std::wstring(command)==L"--mylist-registration-test"||std::wstring(command)==L"--mylist-category-test"||std::wstring(command)==L"--mylist-title-test"||std::wstring(command)==L"--side-redraw-test"||std::wstring(command)==L"--gui-redesign-test";
    const bool exportTest=std::wstring(command)==L"--export-test";
    bool isolatedUiSettings=diskStartupTest||thumbnailRecoveryTest||folderRefreshTest||viewerPolishTest||exportTest;
    if(exportTest){
        wchar_t exe[32768]{};
        if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)))return 1;
        app.settings=fs::path(exe).parent_path()/L"self-test-data"/L"ui-settings.json";
    }else if(!isolatedUiSettings)LoadSettings();else{wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe));auto testRoot=fs::path(exe).parent_path()/L"self-test-data";
        if(!viewerPolishTest){auto prefix=diskStartupTest?L"disk-startup-":folderRefreshTest?L"folder-refresh-":L"thumbnail-recovery-";testRoot/=prefix+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());}
        app.settings=testRoot/L"Data"/L"settings.json";fs::create_directories(app.settings.parent_path());}
    if(std::wstring(command)==L"--self-update-test"){auto folder=AppDirectory()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"self-update-result.txt");int code=0;try{RunSelfUpdateTests(folder,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}winrt::uninit_apartment();return code;}
    if(std::wstring(command).find(L"--settings-write-worker ")==0){
        int count=0;auto args=CommandLineToArgvW(GetCommandLineW(),&count);
        int code=1;
        try{
            if(count!=4)throw std::runtime_error("settings worker arguments");
            auto folder=fs::absolute(args[2]).lexically_normal();
            auto allowed=fs::absolute(AppDirectory()/L"self-test-data").lexically_normal();
            auto relative=folder.lexically_relative(allowed);
            if(relative.empty()||relative.is_absolute()||*relative.begin()==L"..")throw std::runtime_error("settings worker outside test data");
            for(int i=0;i<20;++i)WriteSettingsSections(folder,{{std::wstring(args[3])+std::to_wstring(i),R"({"value":true})"}});
            code=0;
        }catch(...){}
        LocalFree(args);winrt::uninit_apartment();return code;
    }
    if(std::wstring(command)==L"--update-network-test"){auto folder=AppDirectory()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"update-network-result.txt");int code=0;try{RunUpdateNetworkTests(folder,report);}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';code=1;}winrt::uninit_apartment();return code;}
    if(std::wstring(command).find(L"--stage3-evaluate")==0){int count=0;auto args=CommandLineToArgvW(GetCommandLineW(),&count);if(count!=6){LocalFree(args);return 2;}auto log=fs::path(args[2]),photos=fs::path(args[3]),samples=fs::path(args[4]),output=fs::path(args[5]);LocalFree(args);int code=0;std::thread probe([&]{auto init=RoInitialize(RO_INIT_MULTITHREADED);std::ofstream report(output);try{winrt::check_hresult(init);stage3::EvaluateReferences(log,photos,samples,report);report<<"EVALUATION COMPLETED\n";}catch(const winrt::hresult_error& e){report<<"FAILED HRESULT="<<std::hex<<static_cast<unsigned>(e.code())<<'\n';code=1;}catch(const std::exception& e){report<<"FAILED: "<<e.what()<<'\n';code=1;}if(SUCCEEDED(init))RoUninitialize();});probe.join();winrt::uninit_apartment();return code;}
    if(std::wstring(command)==L"--ocr-test"){auto folder=AppDirectory()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"ocr-result.txt");int code=0;try{person_ocr::RunCaptureTests(report);}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';code=1;}winrt::uninit_apartment();return code;}
    if(std::wstring(command)==L"--mdb-performance-test"){
        auto folder=AppDirectory()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"v0511-result.txt");int code=0;
        try{RunV0511Tests(folder,report);report<<"ALL PASSED\n";}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';code=1;}
        winrt::uninit_apartment();return code;
    }
    if(std::wstring(command)==L"--initial-theme-test"){auto folder=AppDirectory()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"v064-result.txt");int code=0;try{RunV064Tests(folder,report);report<<"ALL PASSED\n";}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}winrt::uninit_apartment();return code;}
    if(std::wstring(command)==L"--observation-test"){int result=ObservationTest();winrt::uninit_apartment();return result;}
    if (std::wstring(command) == L"--self-test") { auto result = SelfTest(); winrt::uninit_apartment(); return result; }
    if (std::wstring(command) == L"--photos-test") { auto result = PhotosTest(); winrt::uninit_apartment(); return result; }
    bool performanceUiTest=std::wstring(command)==L"--performance-ui-test"||std::wstring(command)==L"--performance-dialog-test"||std::wstring(command)==L"--performance-shutdown-test";
    bool myListUiTest=std::wstring(command)==L"--mylist-ui-test"||std::wstring(command)==L"--mylist-gallery-test";
    bool cacheExchangeUiTest=std::wstring(command)==L"--cache-exchange-ui-test";
    bool sideRefreshTest=std::wstring(command)==L"--side-refresh-test";
    bool sevenZipTest=std::wstring(command)==L"--sevenzip-test";
    bool observationUiTest=std::wstring(command)==L"--observation-ui-test";
    bool shutdownTest=std::wstring(command)==L"--shutdown-test";
    bool tileTooltipTest=std::wstring(command)==L"--tile-tooltip-test";
    bool licenseDialogTest=std::wstring(command)==L"--license-ui-test";
    bool updateDialogTest=std::wstring(command)==L"--update-ui-test";
    bool comfortTest=std::wstring(command)==L"--comfort-test";
    bool bookmarkCacheTest=std::wstring(command)==L"--bookmark-cache-test";
    bool diskOptionsTest=std::wstring(command)==L"--disk-options-test";
    bool v063Test=std::wstring(command)==L"--v063-test";
    bool v062Test=std::wstring(command)==L"--v062-test";
    bool backdropTest=std::wstring(command)==L"--backdrop-test";
    bool fontLayoutTest=std::wstring(command)==L"--font-layout-test";
    bool repaintTest=std::wstring(command)==L"--repaint-test";
    bool sideTest=std::wstring(command)==L"--side-view-test";
    bool previewTest=std::wstring(command)==L"--preview-test";
    bool peopleTest=std::wstring(command)==L"--people-test";
    bool mdbTest=std::wstring(command)==L"--mdb-test";
    bool idNamesTest=std::wstring(command)==L"--id-names-test";
    bool mdbApplyTest=std::wstring(command)==L"--mdb-apply-test";
    bool browserLayoutTest=std::wstring(command)==L"--browser-layout-test";
    bool mdbSchedulingTest=std::wstring(command)==L"--mdb-scheduling-test";bool shellTest=folderRefreshTest||viewerPolishTest||mdbSchedulingTest||std::wstring(command)==L"--shell-ui-test"||std::wstring(command)==L"--information-theme-test"||std::wstring(command)==L"--bookmark-icon-test"; bool uiTest=diskStartupTest||thumbnailRecoveryTest||shellTest||performanceUiTest||myListUiTest||cacheExchangeUiTest||browserLayoutTest||sideRefreshTest||sevenZipTest||exportTest||observationUiTest||v063Test||v062Test||diskOptionsTest||backdropTest||fontLayoutTest||repaintTest||sideTest||previewTest||peopleTest||mdbApplyTest||idNamesTest||mdbTest||bookmarkCacheTest||tileTooltipTest||licenseDialogTest||updateDialogTest||comfortTest||shutdownTest||std::wstring(command)==L"--ui-test";
    app.suppressMemoryWarning=uiTest;
    if (uiTest) {
        if(!isolatedUiSettings)app.settings = AppDirectory() / L"self-test-data" / L"ui-settings.json";
        fs::create_directories(AppDirectory());
        app.last.clear();app.directories.clear();app.folderItems.clear();app.navigation.clear();app.navigationIndex=-1;app.showBackupImages=true; app.recent.clear(); app.settingsError.clear(); app.settingsProtected = false;
        app.mdbEnabled=false;app.mdbMode=0;app.mdbCapacityMB=100;app.categoryMode=0;app.hideFileNames=false;app.updateAttemptUtc=app.updateSuccessUtc=0;app.residentMode=false;app.residentOcr=false;app.observationColors=DefaultObservationColors();app.observationWrap=true;app.observationAuto=false;app.observationAutoFrequency=1;app.observationMB=10;app.memoryCache=true;app.reuseThumbnailNames=false;app.bookmarkCache=false;app.diskCache=false;app.diskCacheMiB=512;app.diskCacheMinutes=30;app.diskCacheVisits=5;
        app.fontName.clear();app.fontPt=10;app.backgroundPath.clear();app.backgroundCopies.clear();app.backgroundThemes.clear();app.backdropThemeRevision=0;
        app.shellCategory=0;app.shellCollapsed=false;app.shellEdge=L"right";app.settingsSections=63;app.windowWidth=1280;app.windowHeight=720;app.performanceMode=0;app.autoBackup=true;app.backupLimit=10;app.darkTheme=false;app.metadataSearch=false;
        app.autoThumbnails=false;app.sideWidth=400;app.sideHeight=300;app.manualThumbnailWidth=128;app.layout = L"right"; app.thumbnailWidth = app.activeThumbnailWidth = 128; app.cacheMB = 100; app.saveHistory = true; app.bookmarks.clear();
    }
    if((folderRefreshTest||viewerPolishTest)&&!SaveSettings(false))return 1;
    WNDCLASSW preview{}; preview.style=CS_DBLCLKS; preview.lpfnWndProc = PreviewProc; preview.hInstance = instance; preview.lpszClassName = L"KuniPreview"; preview.hCursor = LoadCursorW(nullptr, IDC_ARROW); RegisterClassW(&preview);
    WNDCLASSW simple{}; simple.lpfnWndProc = SimpleProc; simple.hInstance = instance; simple.lpszClassName = L"KuniSimple"; simple.hCursor = LoadCursorW(nullptr, IDC_ARROW); simple.hbrBackground = GetSysColorBrush(COLOR_BTNFACE); RegisterClassW(&simple);
    WNDCLASSW main{}; main.hIcon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_APP_ICON),IMAGE_ICON,GetSystemMetrics(SM_CXICON),GetSystemMetrics(SM_CYICON),LR_SHARED)); main.lpfnWndProc = WindowProc; main.hInstance = instance; main.lpszClassName = L"KuniVRCPhotEditor"; main.hCursor = LoadCursorW(nullptr, IDC_ARROW); main.hbrBackground = GetSysColorBrush(COLOR_BTNFACE); RegisterClassW(&main);
    HWND window = CreateWindowExW(0, main.lpszClassName, L"KuniVRCPhotEditor v" KUNI_VERSION_TEXT L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, app.windowWidth, app.windowHeight, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    SendMessageW(window,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_APP_ICON),IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED)));
    SendMessageW(window,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(main.hIcon));
    if(shutdownTest){SendMessageW(window,WM_CLOSE,0,0);int result=app.closing&&app.activeWorkers==0?0:1;winrt::uninit_apartment();return result;}
    if(uiTest){int result=diskStartupTest?DiskStartupTest():thumbnailRecoveryTest?ThumbnailRecoveryTest():mdbSchedulingTest?MdbSchedulingTest():shellTest?GuiShellTest():performanceUiTest?perf::UiTest():myListUiTest?(std::wstring(command)==L"--mylist-gallery-test"?mylist::GalleryUiTest():mylist::UiTest()):cacheExchangeUiTest?CacheExchangeUiTest():browserLayoutTest?BrowserLayoutTest():sideRefreshTest?SideRefreshTest():sevenZipTest?SevenZipExportTest():exportTest?ImageExportTest():observationUiTest?ObservationUiTest():v063Test?V063Test():v062Test?V062Test():diskOptionsTest?DiskOptionsTest():backdropTest?BackdropTest():fontLayoutTest?FontLayoutTest():repaintTest?RepaintTest():sideTest?SideViewTest():previewTest?PreviewTest():peopleTest?PeopleTest():mdbApplyTest?MdbApplyTest():idNamesTest?IdNamesTest():mdbTest?MdbTest():bookmarkCacheTest?BookmarkCacheTest():tileTooltipTest?TileTooltipTest():licenseDialogTest?LicenseDialogTest():updateDialogTest?UpdateDialogTest():comfortTest?ComfortTest():UiTest();SendMessageW(window,WM_CLOSE,0,0);if(!app.closing||app.activeWorkers)result=1;winrt::uninit_apartment();return result;}
    ShowWindow(window, show); UpdateWindow(window);ConfirmSelfUpdate();StartAutomaticUpdateCheck(window);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if(ImageExportDialogMessage(&message))continue;

        if(message.message==WM_KEYDOWN&&message.wParam==VK_TAB&&app.side)PostMessageW(app.side,WM_APP+16,0,0);
        if(GuiShellInput(message)||BrowserInput(message))continue;

        if (message.message == WM_MOUSEWHEEL) {
            // Route by pointer location even when another control has keyboard focus.
            POINT point{ static_cast<short>(LOWORD(message.lParam)), static_cast<short>(HIWORD(message.lParam)) };
            HWND hovered = WindowFromPoint(point);
            if(SideWheel(hovered,message.wParam,message.lParam))continue;
            if(CategoryWheel(hovered,message.wParam,message.lParam))continue;
            if (hovered == app.simple || IsChild(app.simple, hovered)) { SendMessageW(app.simple, WM_MOUSEWHEEL, message.wParam, message.lParam); continue; }
            if (hovered == app.list || hovered == app.preview || hovered == app.details) {
                SendMessageW(hovered, WM_MOUSEWHEEL, message.wParam, message.lParam); continue;
            }
        }
        if (!IsDialogMessageW(window, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
    }
    winrt::uninit_apartment(); return static_cast<int>(message.wParam);
}
