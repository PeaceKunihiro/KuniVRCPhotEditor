int DiskOptionsTest();
int DiskStartupTest();
int BrowserLayoutTest();
#include "UpdateChecker.h"
#include "SelfUpdate.h"
#include "ImageExport.h"
#include "CacheExchange.h"
#include "MyList.h"
#include "Performance.h"
#include "GuiTestMode.h"
#include <string_view>
#include "AppVersion.h"
#include "ViewerRuntime.h"
#include "PhotosLauncher.h"
#include "resource.h"
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
void RunThumbnailPerformanceTests(const fs::path&,std::ostream&);
void RunImageDecodeTests(const fs::path&,std::ostream&);
void RunCacheCapacityTests(const fs::path&,std::ostream&);
void RunDiskIndexTests(const fs::path&,std::ostream&);
namespace {
enum class Action {
    Normal, Decode, ApplyUpdate, Updated, UpdateTestHold, UpdateTestParent,
    DiskIndex, Journal, ImageViewerLaunch, CacheCapacity, ImageDecode, ThumbnailCache,
    CacheExchange, MyList, Performance, SelfUpdate, SettingsWorker, UpdateNetwork,
    Stage3Evaluate, Ocr, MdbPerformance, InitialTheme, Observation, SelfTest, Photos, Ui
};

enum class UiSettings { Existing, Export, DiskStartup, ThumbnailRecovery, FolderRefresh, ViewerPolish };

struct LaunchOption {
    std::wstring_view name;
    Action action;
    int arguments = 0;
    int (*test)() = nullptr;
    UiSettings settings = UiSettings::Existing;

    constexpr LaunchOption(std::wstring_view name, Action action, int arguments = 0)
        : name(name), action(action), arguments(arguments) {}
    constexpr LaunchOption(std::wstring_view name, int (*test)(), UiSettings settings = UiSettings::Existing)
        : name(name), action(Action::Ui), test(test), settings(settings) {}
};

template<GuiTestMode mode>
int RunGuiTest() { return GuiShellTest(mode); }

template<perf::UiTestMode mode>
int RunPerformanceUiTest() { return perf::UiTest(mode); }

constexpr LaunchOption NormalLaunch{L"", Action::Normal};
constexpr LaunchOption Options[]{
    {L"--mylist-decode-worker", Action::Decode, 5},
    {L"--apply-update", Action::ApplyUpdate, 2},
    {L"--updated", Action::Updated, 1},
    {L"--update-test-hold", Action::UpdateTestHold, 1},
    {L"--update-test-parent", Action::UpdateTestParent, 1},
    {L"--settings-write-worker", Action::SettingsWorker, 2},
    {L"--stage3-evaluate", Action::Stage3Evaluate, 4},
    {L"--disk-index-test", Action::DiskIndex},
    {L"--stage3-journal-test", Action::Journal},
    {L"--image-viewer-launch-test", Action::ImageViewerLaunch},
    {L"--cache-capacity-test", Action::CacheCapacity},
    {L"--image-decode-test", Action::ImageDecode},
    {L"--thumbnail-cache-test", Action::ThumbnailCache},
    {L"--cache-exchange-test", Action::CacheExchange},
    {L"--mylist-test", Action::MyList},
    {L"--performance-test", Action::Performance},
    {L"--self-update-test", Action::SelfUpdate},
    {L"--update-network-test", Action::UpdateNetwork},
    {L"--ocr-test", Action::Ocr},
    {L"--mdb-performance-test", Action::MdbPerformance},
    {L"--initial-theme-test", Action::InitialTheme},
    {L"--observation-test", Action::Observation},
    {L"--self-test", Action::SelfTest},
    {L"--photos-test", Action::Photos},
    {L"--disk-startup-test", DiskStartupTest, UiSettings::DiskStartup},
    {L"--thumbnail-recovery-test", ThumbnailRecoveryTest, UiSettings::ThumbnailRecovery},
    {L"--folder-refresh-test", RunGuiTest<GuiTestMode::FolderRefresh>, UiSettings::FolderRefresh},
    {L"--thumbnail-limit-test", RunGuiTest<GuiTestMode::ThumbnailLimit>, UiSettings::ViewerPolish},
    {L"--display-reuse-test", RunGuiTest<GuiTestMode::DisplayReuse>, UiSettings::ViewerPolish},
    {L"--splitter-redraw-test", RunGuiTest<GuiTestMode::SplitterRedraw>, UiSettings::ViewerPolish},
    {L"--viewer-polish-test", RunGuiTest<GuiTestMode::ViewerPolish>, UiSettings::ViewerPolish},
    {L"--grid-caption-test", RunGuiTest<GuiTestMode::GridCaption>, UiSettings::ViewerPolish},
    {L"--mylist-registration-test", RunGuiTest<GuiTestMode::MyListRegistration>, UiSettings::ViewerPolish},
    {L"--mylist-category-test", RunGuiTest<GuiTestMode::MyListCategory>, UiSettings::ViewerPolish},
    {L"--mylist-title-test", RunGuiTest<GuiTestMode::MyListTitle>, UiSettings::ViewerPolish},
    {L"--side-redraw-test", RunGuiTest<GuiTestMode::SideRedraw>, UiSettings::ViewerPolish},
    {L"--gui-redesign-test", RunGuiTest<GuiTestMode::Redesign>, UiSettings::ViewerPolish},
    {L"--export-test", ImageExportTest, UiSettings::Export},
    {L"--shell-ui-test", RunGuiTest<GuiTestMode::Shell>},
    {L"--information-theme-test", RunGuiTest<GuiTestMode::InformationTheme>},
    {L"--bookmark-icon-test", RunGuiTest<GuiTestMode::Bookmark>},
    {L"--performance-ui-test", RunPerformanceUiTest<perf::UiTestMode::Full>},
    {L"--performance-dialog-test", RunPerformanceUiTest<perf::UiTestMode::Dialog>},
    {L"--performance-shutdown-test", RunPerformanceUiTest<perf::UiTestMode::Shutdown>},
    {L"--mylist-ui-test", mylist::UiTest},
    {L"--mylist-gallery-test", mylist::GalleryUiTest},
    {L"--cache-exchange-ui-test", CacheExchangeUiTest},
    {L"--browser-layout-test", BrowserLayoutTest},
    {L"--side-refresh-test", SideRefreshTest},
    {L"--sevenzip-test", SevenZipExportTest},
    {L"--observation-ui-test", ObservationUiTest},
    {L"--v063-test", V063Test},
    {L"--v062-test", V062Test},
    {L"--disk-options-test", DiskOptionsTest},
    {L"--backdrop-test", BackdropTest},
    {L"--font-layout-test", FontLayoutTest},
    {L"--repaint-test", RepaintTest},
    {L"--side-view-test", SideViewTest},
    {L"--preview-test", PreviewTest},
    {L"--people-test", PeopleTest},
    {L"--mdb-apply-test", MdbApplyTest},
    {L"--id-names-test", IdNamesTest},
    {L"--mdb-test", MdbTest},
    {L"--bookmark-cache-test", BookmarkCacheTest},
    {L"--tile-tooltip-test", TileTooltipTest},
    {L"--license-ui-test", LicenseDialogTest},
    {L"--update-ui-test", UpdateDialogTest},
    {L"--comfort-test", ComfortTest},
    {L"--mdb-scheduling-test", MdbSchedulingTest},
    {L"--shutdown-test", +[] { return 0; }},
    {L"--ui-test", UiTest}
};

bool normalApplicationLaunch = true;

bool IsOption(std::wstring_view argument) { return argument.substr(0, 2) == L"--"; }

const LaunchOption* ParseLaunch(int count, const wchar_t* const* args, const char*& error) {
    if (!args || count < 1) {
        error = "Could not read the startup arguments.\r\n";
        return nullptr;
    }
    if (count == 1) return &NormalLaunch;
    if (!IsOption(args[1])) {
        for (int i = 2; i < count; ++i) {
            if (IsOption(args[i])) {
                error = "A startup option must precede its arguments.\r\n";
                return nullptr;
            }
        }
        return &NormalLaunch;
    }
    for (const auto& option : Options) {
        if (option.name != args[1]) continue;
        if (count == option.arguments + 2) {
            const bool valid = std::all_of(args + 2, args + count, [](const wchar_t* arg) {
                return *arg && !IsOption(arg);
            });
            if (valid) return &option;
        }
        error = "Wrong or empty arguments for the startup option.\r\n";
        return nullptr;
    }
    error = "Unknown startup option.\r\n";
    return nullptr;
}

int ArgumentError(const char* error) {
    OutputDebugStringA(error);
    auto output = GetStdHandle(STD_ERROR_HANDLE);
    DWORD written = 0;
    if (output && output != INVALID_HANDLE_VALUE)
        WriteFile(output, error, static_cast<DWORD>(strlen(error)), &written, nullptr);
    return 2;
}
}

bool NormalApplicationLaunch() { return normalApplicationLaunch; }

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    int argumentCount = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    struct Arguments { LPWSTR* value; ~Arguments() { LocalFree(value); } } arguments{args};
    const char* argumentError = nullptr;
    const auto* option = ParseLaunch(argumentCount, args, argumentError);
    if (!option) return ArgumentError(argumentError);

    const auto action = option->action;
    normalApplicationLaunch = action == Action::Normal || action == Action::Updated;
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
    INITCOMMONCONTROLSEX controls{ sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES }; InitCommonControlsEx(&controls);
    if(!LoadLibraryW(L"Msftedit.dll"))return 1;
    if (action == Action::Decode) return mylist::RunDecodeWorker(args);

    int updateResult = 0;
    switch (action) {
    case Action::Normal:
        if (argumentCount == 1 && DispatchSelfUpdate(UpdateLaunch::Startup, args, updateResult)) return updateResult;
        break;
    case Action::ApplyUpdate:
        DispatchSelfUpdate(UpdateLaunch::Apply, args, updateResult);
        return updateResult;
    case Action::Updated:
        if (DispatchSelfUpdate(UpdateLaunch::Restart, args, updateResult)) return updateResult;
        break;
    case Action::UpdateTestHold:
        DispatchSelfUpdate(UpdateLaunch::TestHold, args, updateResult);
        return updateResult;
    case Action::UpdateTestParent:
        DispatchSelfUpdate(UpdateLaunch::TestParent, args, updateResult);
        return updateResult;
    default:
        break;
    }
    if(action == Action::DiskIndex){
        wchar_t exe[32768]{};
        if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)))return 1;
        const auto root=fs::path(exe).parent_path()/L"self-test-data";
        fs::create_directories(root);
        std::ofstream report(root/L"disk-index-result.txt");
        int code=0;
        try{RunDiskIndexTests(root,report);report<<"ALL PASSED\n";}
        catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';code=1;}
        catch(const winrt::hresult_error& e){report<<"FAIL: "<<winrt::to_string(e.message())<<'\n';code=1;}
        return code;
    }
    if(action == Action::Journal){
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
        return code;
    }
    if(action == Action::ImageViewerLaunch){wchar_t exe[32768]{};if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)))return 1;auto root=fs::path(exe).parent_path()/L"self-test-data";fs::create_directories(root);std::ofstream report(root/L"image-viewer-launch-result.txt");int code=0;try{RunImageViewerLaunchTests(root,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}return code;}
    if(action == Action::CacheCapacity){wchar_t exe[32768]{};if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)))return 1;auto root=fs::path(exe).parent_path()/L"self-test-data";fs::create_directories(root);std::ofstream report(root/L"cache-capacity-result.txt");int code=0;try{RunCacheCapacityTests(root,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}return code;}
    if(action == Action::ImageDecode){wchar_t exe[32768]{};if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)))return 1;auto root=fs::path(exe).parent_path()/L"self-test-data";fs::create_directories(root);std::ofstream report(root/L"image-decode-result.txt");int code=0;try{RunImageDecodeTests(root,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}return code;}
    if(action == Action::ThumbnailCache){wchar_t executable[32768]{};if(!GetModuleFileNameW(nullptr,executable,ARRAYSIZE(executable)))return 1;auto folder=fs::path(executable).parent_path()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"thumbnail-cache-result.txt");int code=0;try{RunThumbnailPerformanceTests(folder,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& error){report<<"FAIL: "<<error.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}return code;}
    if(action == Action::CacheExchange){wchar_t executable[32768]{};if(!GetModuleFileNameW(nullptr,executable,ARRAYSIZE(executable)))return 1;auto folder=fs::path(executable).parent_path()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"cache-exchange-result.txt");int code=0;try{RunCacheExchangeTests(folder,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& error){report<<"FAIL: "<<error.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}return code;}
    if(action == Action::MyList){wchar_t executable[32768]{};if(!GetModuleFileNameW(nullptr,executable,ARRAYSIZE(executable)))return 1;auto folder=fs::path(executable).parent_path()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"mylist-result.txt");int code=0;try{mylist::RunTests(folder,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected exception"<<std::endl;code=1;}return code;}
    if(action == Action::Performance){wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe));auto root=fs::path(exe).parent_path()/L"self-test-data";fs::create_directories(root);std::ofstream report(root/L"performance-result.txt");int code=0;try{perf::RunTests(root,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}catch(...){report<<"FAIL: unexpected error"<<std::endl;code=1;}return code;}
    const auto testSettings = option->settings;
    const bool isolatedUiSettings = testSettings != UiSettings::Existing;
    if (!isolatedUiSettings) {
        LoadSettings();
    } else {
        wchar_t executable[32768]{};
        if (!GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable))) return 1;
        auto testRoot = fs::path(executable).parent_path() / L"self-test-data";
        if (testSettings == UiSettings::Export) {
            app.settings = testRoot / L"ui-settings.json";
        } else {
            const wchar_t* prefix = nullptr;
            switch (testSettings) {
            case UiSettings::DiskStartup: prefix = L"disk-startup-"; break;
            case UiSettings::ThumbnailRecovery: prefix = L"thumbnail-recovery-"; break;
            case UiSettings::FolderRefresh: prefix = L"folder-refresh-"; break;
            default: break;
            }
            if (prefix) testRoot /= prefix + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
            app.settings = testRoot / L"Data" / L"settings.json";
            fs::create_directories(app.settings.parent_path());
        }
    }
    if(action == Action::SelfUpdate){auto folder=AppDirectory()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"self-update-result.txt");int code=0;try{RunSelfUpdateTests(folder,report);report<<"ALL PASSED"<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}return code;}
    if(action == Action::SettingsWorker){
        int code=1;
        try{
            auto folder=fs::absolute(args[2]).lexically_normal();
            auto allowed=fs::absolute(AppDirectory()/L"self-test-data").lexically_normal();
            auto relative=folder.lexically_relative(allowed);
            if(relative.empty()||relative.is_absolute()||*relative.begin()==L"..")throw std::runtime_error("settings worker outside test data");
            for(int i=0;i<20;++i)WriteSettingsSections(folder,{{std::wstring(args[3])+std::to_wstring(i),R"({"value":true})"}});
            code=0;
        }catch(...){}
        return code;
    }
    if(action == Action::UpdateNetwork){auto folder=AppDirectory()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"update-network-result.txt");int code=0;try{RunUpdateNetworkTests(folder,report);}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';code=1;}return code;}
    if(action == Action::Stage3Evaluate){auto log=fs::path(args[2]),photos=fs::path(args[3]),samples=fs::path(args[4]),output=fs::path(args[5]);int code=0;std::thread probe([&]{auto init=RoInitialize(RO_INIT_MULTITHREADED);std::ofstream report(output);try{winrt::check_hresult(init);stage3::EvaluateReferences(log,photos,samples,report);report<<"EVALUATION COMPLETED\n";}catch(const winrt::hresult_error& e){report<<"FAILED HRESULT="<<std::hex<<static_cast<unsigned>(e.code())<<'\n';code=1;}catch(const std::exception& e){report<<"FAILED: "<<e.what()<<'\n';code=1;}if(SUCCEEDED(init))RoUninitialize();});probe.join();return code;}
    if(action == Action::Ocr){auto folder=AppDirectory()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"ocr-result.txt");int code=0;try{person_ocr::RunCaptureTests(report);}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';code=1;}return code;}
    if(action == Action::MdbPerformance){
        auto folder=AppDirectory()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"v0511-result.txt");int code=0;
        try{RunV0511Tests(folder,report);report<<"ALL PASSED\n";}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';code=1;}
        return code;
    }
    if(action == Action::InitialTheme){auto folder=AppDirectory()/L"self-test-data";fs::create_directories(folder);std::ofstream report(folder/L"v064-result.txt");int code=0;try{RunV064Tests(folder,report);report<<"ALL PASSED\n";}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;code=1;}return code;}
    if (action == Action::Observation) return ObservationTest();
    if (action == Action::SelfTest) return SelfTest();
    if (action == Action::Photos) return PhotosTest();
    const bool uiTest = action == Action::Ui;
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
    if ((testSettings == UiSettings::FolderRefresh || testSettings == UiSettings::ViewerPolish) && !SaveSettings(false)) return 1;
    WNDCLASSW preview{}; preview.style=CS_DBLCLKS; preview.lpfnWndProc = PreviewProc; preview.hInstance = instance; preview.lpszClassName = L"KuniPreview"; preview.hCursor = LoadCursorW(nullptr, IDC_ARROW); RegisterClassW(&preview);
    WNDCLASSW simple{}; simple.lpfnWndProc = SimpleProc; simple.hInstance = instance; simple.lpszClassName = L"KuniSimple"; simple.hCursor = LoadCursorW(nullptr, IDC_ARROW); simple.hbrBackground = GetSysColorBrush(COLOR_BTNFACE); RegisterClassW(&simple);
    WNDCLASSW main{}; main.hIcon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_APP_ICON),IMAGE_ICON,GetSystemMetrics(SM_CXICON),GetSystemMetrics(SM_CYICON),LR_SHARED)); main.lpfnWndProc = WindowProc; main.hInstance = instance; main.lpszClassName = L"KuniVRCPhotEditor"; main.hCursor = LoadCursorW(nullptr, IDC_ARROW); main.hbrBackground = GetSysColorBrush(COLOR_BTNFACE); RegisterClassW(&main);
    HWND window = CreateWindowExW(0, main.lpszClassName, L"KuniVRCPhotEditor v" KUNI_VERSION_TEXT L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, app.windowWidth, app.windowHeight, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    SendMessageW(window,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_APP_ICON),IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED)));
    SendMessageW(window,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(main.hIcon));
    if (uiTest) {
        int result = option->test();
        SendMessageW(window, WM_CLOSE, 0, 0);
        return app.closing && !app.activeWorkers ? result : 1;
    }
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
    return static_cast<int>(message.wParam);
}
