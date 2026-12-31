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
    case Action::OverwriteRecovery: return RunFileTest(root, L"overwrite-recovery-result.txt", overwrite::RunTests);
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
