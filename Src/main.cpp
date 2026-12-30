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

struct LaunchOption {
    std::wstring_view name;
    Action action;
    int arguments = 0;
    int (*test)() = nullptr;
    bool seedSettings = false;

    constexpr LaunchOption(std::wstring_view name, Action action, int arguments = 0)
        : name(name), action(action), arguments(arguments) {}
    constexpr LaunchOption(std::wstring_view name, int (*test)(), bool seedSettings = false)
        : name(name), action(Action::Ui), test(test), seedSettings(seedSettings) {}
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
    {L"--disk-startup-test", DiskStartupTest},
    {L"--thumbnail-recovery-test", ThumbnailRecoveryTest},
    {L"--folder-refresh-test", RunGuiTest<GuiTestMode::FolderRefresh>, true},
    {L"--thumbnail-limit-test", RunGuiTest<GuiTestMode::ThumbnailLimit>, true},
    {L"--display-reuse-test", RunGuiTest<GuiTestMode::DisplayReuse>, true},
    {L"--splitter-redraw-test", RunGuiTest<GuiTestMode::SplitterRedraw>, true},
    {L"--viewer-polish-test", RunGuiTest<GuiTestMode::ViewerPolish>, true},
    {L"--grid-caption-test", RunGuiTest<GuiTestMode::GridCaption>, true},
    {L"--mylist-registration-test", RunGuiTest<GuiTestMode::MyListRegistration>, true},
    {L"--mylist-category-test", RunGuiTest<GuiTestMode::MyListCategory>, true},
    {L"--mylist-title-test", RunGuiTest<GuiTestMode::MyListTitle>, true},
    {L"--side-redraw-test", RunGuiTest<GuiTestMode::SideRedraw>, true},
    {L"--gui-redesign-test", RunGuiTest<GuiTestMode::Redesign>, true},
    {L"--export-test", ImageExportTest},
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

void WriteProcessOutput(DWORD stream, const std::string& text) {
    auto output = GetStdHandle(stream);
    if (!output || output == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(output, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
}

void TestDiagnostic(const std::string& message) {
    auto text = message + "\r\n";
    OutputDebugStringA(text.c_str());
    WriteProcessOutput(STD_ERROR_HANDLE, text);
}

int ArgumentError(const char* error) {
    TestDiagnostic(error);
    return 2;
}

constexpr wchar_t TestRunVariable[] = L"KUNI_TEST_RUN_ROOT";
bool testLogFailed = false;

fs::path ExecutableDirectory() {
    wchar_t path[32768]{};
    const auto length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!length || length == ARRAYSIZE(path)) throw std::runtime_error("Cannot locate the executable");
    return fs::path(path).parent_path();
}

fs::path NewTestRun() {
    auto base = ExecutableDirectory() / L"self-test-data";
    fs::create_directories(base);
    const auto attributes = GetFileAttributesW(base.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("Test data directory is unavailable or redirected");
    auto run = base / (L"r-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(run)) throw std::runtime_error("Test run directory already exists");
    winrt::check_bool(SetEnvironmentVariableW(TestRunVariable, run.c_str()));
    fs::create_directory(run / L"Data");
    return run;
}
}

TestReport::TestReport(const fs::path& path) : std::ofstream(path) {
    if (!is_open()) throw std::runtime_error("Cannot open test log: " + winrt::to_string(path.wstring()));
}

TestReport::~TestReport() {
    if (is_open()) close();
    if (!*this) testLogFailed = true;
}

fs::path TestRepository() { return ExecutableDirectory().parent_path().parent_path(); }

bool PathInTestRun(const fs::path& path, const fs::path& run) {
    if (run.empty()) return false;
    const auto relative = fs::weakly_canonical(path).lexically_relative(fs::canonical(run));
    return !relative.empty() && !relative.is_absolute() && *relative.begin() != L".." && relative != L".";
}

fs::path InheritedTestRun() {
    wchar_t value[32768]{};
    const auto size = GetEnvironmentVariableW(TestRunVariable, value, ARRAYSIZE(value));
    if (!size || size >= ARRAYSIZE(value)) return {};
    const fs::path run(value);
    const auto base = ExecutableDirectory() / L"self-test-data";
    if (_wcsicmp(run.parent_path().c_str(), base.c_str()) != 0 ||
        run.filename().wstring().rfind(L"r-", 0) != 0) return {};
    auto plainDirectory = [](const fs::path& path) {
        const auto attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) &&
            !(attributes & FILE_ATTRIBUTE_REPARSE_POINT);
    };
    return plainDirectory(base) && plainDirectory(run) ? run : fs::path{};
}

bool NormalApplicationLaunch() { return normalApplicationLaunch; }

namespace {
int RunViewer(HINSTANCE instance, int show, const LaunchOption& option) {
    const bool uiTest = option.action == Action::Ui;
    app.suppressMemoryWarning=uiTest;
    if (uiTest) {
        app.last.clear();app.directories.clear();app.folderItems.clear();app.navigation.clear();app.navigationIndex=-1;app.showBackupImages=true; app.recent.clear(); app.settingsError.clear(); app.settingsProtected = false;
        app.mdbEnabled=false;app.mdbMode=0;app.mdbCapacityMB=100;app.categoryMode=0;app.hideFileNames=false;app.updateAttemptUtc=app.updateSuccessUtc=0;app.residentMode=false;app.residentOcr=false;app.observationColors=DefaultObservationColors();app.observationWrap=true;app.observationAuto=false;app.observationAutoFrequency=1;app.observationMB=10;app.memoryCache=true;app.reuseThumbnailNames=false;app.bookmarkCache=false;app.diskCache=false;app.diskCacheMiB=512;app.diskCacheMinutes=30;app.diskCacheVisits=5;
        app.fontName.clear();app.fontPt=10;app.backgroundPath.clear();app.backgroundCopies.clear();app.backgroundThemes.clear();app.backdropThemeRevision=0;
        app.shellCategory=0;app.shellCollapsed=false;app.shellEdge=L"right";app.settingsSections=63;app.windowWidth=1280;app.windowHeight=720;app.performanceMode=0;app.autoBackup=true;app.backupLimit=10;app.darkTheme=false;app.metadataSearch=false;
        app.autoThumbnails=false;app.sideWidth=400;app.sideHeight=300;app.manualThumbnailWidth=128;app.layout = L"right"; app.thumbnailWidth = app.activeThumbnailWidth = 128; app.cacheMB = 100; app.saveHistory = true; app.bookmarks.clear();
    }
    if (option.seedSettings && !SaveSettings(false)) return 1;
    WNDCLASSW preview{}; preview.style=CS_DBLCLKS; preview.lpfnWndProc = PreviewProc; preview.hInstance = instance; preview.lpszClassName = L"KuniPreview"; preview.hCursor = LoadCursorW(nullptr, IDC_ARROW); RegisterClassW(&preview);
    WNDCLASSW simple{}; simple.lpfnWndProc = SimpleProc; simple.hInstance = instance; simple.lpszClassName = L"KuniSimple"; simple.hCursor = LoadCursorW(nullptr, IDC_ARROW); simple.hbrBackground = GetSysColorBrush(COLOR_BTNFACE); RegisterClassW(&simple);
    WNDCLASSW main{}; main.hIcon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_APP_ICON),IMAGE_ICON,GetSystemMetrics(SM_CXICON),GetSystemMetrics(SM_CYICON),LR_SHARED)); main.lpfnWndProc = WindowProc; main.hInstance = instance; main.lpszClassName = L"KuniVRCPhotEditor"; main.hCursor = LoadCursorW(nullptr, IDC_ARROW); main.hbrBackground = GetSysColorBrush(COLOR_BTNFACE); RegisterClassW(&main);
    HWND window = CreateWindowExW(0, main.lpszClassName, L"KuniVRCPhotEditor v" KUNI_VERSION_TEXT L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, app.windowWidth, app.windowHeight, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    SendMessageW(window,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_APP_ICON),IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED)));
    SendMessageW(window,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(main.hIcon));
    if (uiTest) {
        int result = 1;
        try {
            result = option.test();
        } catch (...) {
            SendMessageW(window, WM_CLOSE, 0, 0);
            throw;
        }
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

using FileTest = void (*)(const fs::path&, std::ostream&);

int RunFileTest(const fs::path& root, const wchar_t* name, FileTest test) {
    TestReport report(root / name);
    try {
        test(root, report);
        report << "ALL PASSED\n";
        return 0;
    } catch (const winrt::hresult_error& error) {
        report << "FAIL: " << winrt::to_string(error.message()) << '\n';
    } catch (const std::exception& error) {
        report << "FAIL: " << error.what() << '\n';
    } catch (...) {
        report << "FAIL: unexpected exception\n";
    }
    return 1;
}

int RunTest(HINSTANCE instance, int show, const LaunchOption& option, const fs::path& root,
    const wchar_t* const* args) {
    switch (option.action) {
    case Action::Ui:
        if (option.test == DiskOptionsTest || option.test == BookmarkCacheTest)
            WriteTestImage(root / L"sample.jpg");
        if (option.test == IdNamesTest || option.test == MdbApplyTest || option.test == MdbTest || option.test == PeopleTest)
            WriteTestImage(root / L"sample-日本語.png");
        return RunViewer(instance, show, option);
    case Action::DiskIndex: return RunFileTest(root, L"disk-index-result.txt", RunDiskIndexTests);
    case Action::Journal: return RunFileTest(root, L"stage3-journal-result.txt", stage3::RunJournalTests);
    case Action::ImageViewerLaunch: return RunFileTest(root, L"image-viewer-launch-result.txt", RunImageViewerLaunchTests);
    case Action::CacheCapacity: return RunFileTest(root, L"cache-capacity-result.txt", RunCacheCapacityTests);
    case Action::ImageDecode: return RunFileTest(root, L"image-decode-result.txt", RunImageDecodeTests);
    case Action::ThumbnailCache: return RunFileTest(root, L"thumbnail-cache-result.txt", RunThumbnailPerformanceTests);
    case Action::CacheExchange: return RunFileTest(root, L"cache-exchange-result.txt", RunCacheExchangeTests);
    case Action::MyList: return RunFileTest(root, L"mylist-result.txt", mylist::RunTests);
    case Action::Performance: return RunFileTest(root, L"performance-result.txt", perf::RunTests);
    case Action::SelfUpdate: return RunFileTest(root, L"self-update-result.txt", RunSelfUpdateTests);
    case Action::UpdateNetwork: return RunFileTest(root, L"update-network-result.txt", RunUpdateNetworkTests);
    case Action::Ocr: {
        DWORD session = 0;
        if (!ProcessIdToSessionId(GetCurrentProcessId(), &session) || session == 0) {
            TestReport report(root / L"ocr-result.txt");
            report << "SKIP: OCR capture requires an interactive desktop session\n";
            return TestSkipped;
        }
        return RunFileTest(root, L"ocr-result.txt",
            [](const fs::path&, std::ostream& report) { person_ocr::RunCaptureTests(report); });
    }
    case Action::MdbPerformance: return RunFileTest(root, L"v0511-result.txt", RunV0511Tests);
    case Action::InitialTheme: return RunFileTest(root, L"v064-result.txt", RunV064Tests);
    case Action::Observation: return ObservationTest();
    case Action::SelfTest: return SelfTest();
    case Action::Photos: return PhotosTest();
    case Action::Stage3Evaluate: {
        // Explicit evaluation keeps its caller-specified inputs and report path.
        TestReport report{fs::path(args[5])};
        int result = 0;
        std::thread probe([&] {
            const auto init = RoInitialize(RO_INIT_MULTITHREADED);
            try {
                winrt::check_hresult(init);
                stage3::EvaluateReferences(args[2], args[3], args[4], report);
                report << "EVALUATION COMPLETED\n";
            } catch (const winrt::hresult_error& error) {
                report << "FAILED HRESULT=" << std::hex << static_cast<unsigned>(error.code()) << '\n';
                result = 1;
            } catch (const std::exception& error) {
                report << "FAILED: " << error.what() << '\n';
                result = 1;
            } catch (...) {
                report << "FAILED: unexpected exception\n";
                result = 1;
            }
            if (SUCCEEDED(init)) RoUninitialize();
        });
        probe.join();
        return result;
    }
    default:
        throw std::logic_error("Unexpected test mode");
    }
}

int RunIsolatedTest(HINSTANCE instance, int show, const LaunchOption& option, const wchar_t* const* args) {
    auto root = NewTestRun();
    app.settings = root / L"Data" / L"settings.json";
    const auto resultPath = root / L"test-result.txt";
    WriteProcessOutput(STD_OUTPUT_HANDLE, winrt::to_string(root.wstring()) + "\r\n");
    TestReport summary(resultPath);
    int result = 1;
    try {
        result = RunTest(instance, show, option, root, args);
    } catch (const winrt::hresult_error& error) {
        summary << "FAIL: " << winrt::to_string(error.message()) << '\n';
    } catch (const std::exception& error) {
        summary << "FAIL: " << error.what() << '\n';
    } catch (...) {
        summary << "FAIL: unexpected exception\n";
    }
    if (testLogFailed) {
        summary << "FAIL: could not finish writing the test log\n";
        result = 1;
    }
    summary << (result == 0 ? "PASS" : result == TestSkipped ? "SKIP" : "FAIL") << '\n';
    summary.close();
    if (!summary) throw std::runtime_error("Cannot finish writing the test result");
    return result;
}
}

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

    if (normalApplicationLaunch) {
        LoadSettings();
        return RunViewer(instance, show, *option);
    }
    try {
        if (action == Action::SettingsWorker) {
            const auto folder = fs::absolute(args[2]).lexically_normal();
            if (!PathInTestRun(folder, InheritedTestRun()))
                throw std::runtime_error("Settings worker output is outside the current test run");
            fs::create_directories(folder);
            for (int i = 0; i < 20; ++i)
                WriteSettingsSections(folder, {{std::wstring(args[3]) + std::to_wstring(i), R"({"value":true})"}});
            return 0;
        }
        return RunIsolatedTest(instance, show, *option, args);
    } catch (const winrt::hresult_error& error) {
        TestDiagnostic(winrt::to_string(error.message()));
    } catch (const std::exception& error) {
        TestDiagnostic(error.what());
    } catch (...) {
        TestDiagnostic("Unexpected test failure");
    }
    return 1;
}
