namespace {
int testInterrupt;

void EndWorkerAt(const fs::path& image, int point) {
    wchar_t executable[32768]{};
    winrt::check_bool(GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable)) != 0);
    auto command = L"\"" + std::wstring(executable) + L"\" --overwrite-recovery-worker \"" +
        image.wstring() + L"\" " + std::to_wstring(point);
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    winrt::check_bool(CreateProcessW(executable, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
        nullptr, nullptr, &startup, &process));
    winrt::handle child(process.hProcess), thread(process.hThread);
    if (WaitForSingleObject(child.get(), 15000) != WAIT_OBJECT_0) {
        TerminateProcess(child.get(), 99);
        WaitForSingleObject(child.get(), 3000);
        throw std::runtime_error("overwrite worker timed out");
    }
    DWORD code = 0;
    winrt::check_bool(GetExitCodeProcess(child.get(), &code));
    if (code != DWORD(90 + point)) throw std::runtime_error("overwrite worker did not reach the interruption point");
}
}

void InterruptForTest(int point) {
    if (point == testInterrupt) {
        TerminateProcess(GetCurrentProcess(), 90 + point);
        throw std::runtime_error("could not terminate overwrite worker");
    }
}

int RunInterruptWorker(const fs::path& image, int point) {
    if (point < 1 || point > 3) return 2;
    testInterrupt = point;
    MetadataEdit edit;
    edit.actions[1] = EditAction::Set;
    edit.values[1] = L"Recovery test";
    SaveMetadataOverwrite(image.wstring(), MetadataFingerprint(image.wstring()), edit, point == 2, 10,
        image.parent_path() / L"Data" / L"backups.json");
    return 1;
}

void RunTests(const fs::path& directory, std::ostream& report) {
    MetadataEdit edit;
    edit.actions[1] = EditAction::Set;
    edit.values[1] = L"Recovery test";
    auto require = [&](bool result, const char* description) {
        if (!result) throw std::runtime_error(description);
        report << "PASS: " << description << '\n';
    };
    for (int point : {0, 1, 2, 3}) {
        const auto root = directory / (L"overwrite-" + std::to_wstring(point));
        fs::create_directories(root);
        const auto ledger = root / L"Data" / L"backups.json";
        const auto image = root / L"source.png";
        WriteTestImage(image);
        const auto before = MetadataFingerprint(image.wstring());
        const bool backup = point == 2;
        if (!point) {
            SaveMetadataOverwrite(image.wstring(), before, edit, false, 10, ledger);
            require(ReadRecords(ledger).empty() && MetadataFingerprint(image.wstring()) != before,
                "normal save verifies the new image and removes its record");
            continue;
        }
        EndWorkerAt(image, point);
        const auto entries = ReadRecords(ledger);
        require(entries.size() == 1 && !entries[0].invalid, "interrupted save leaves a valid record");
        const auto& entry = entries[0];
        if (point == 3) {
            require(MetadataFingerprint(image.wstring()) == before && fs::exists(entry.stage) && !fs::exists(entry.recovery),
                "interruption after record commit leaves the original and prepared edit in place");
            continue;
        }
        require(MetadataFingerprint(entry.recovery.wstring()) == before, "original bytes remain at the recovery path");
        require(point == 1 ? (!fs::exists(image) && fs::exists(entry.stage)) :
            (MetadataFingerprint(image.wstring()) == entry.after && !fs::exists(entry.stage)),
            "inspection does not finish or undo an interrupted replacement");
        if (backup) {
            require(ProtectsBackup(entries, entry.backup) && !TrimBackupStorage(ledger, 0) &&
                MetadataFingerprint(entry.backup.wstring()) == entry.backupFingerprint,
                "unreviewed backup survives capacity pruning");
            require(!RecycleBackup(entry.backup.wstring(), nullptr, ledger) && fs::exists(entry.backup),
                "unreviewed backup cannot be recycled through the app");
        }
        bool blocked = false;
        try { SaveMetadataOverwrite(image.wstring(), before, edit, false, 10, ledger); }
        catch (const Interrupted&) { blocked = true; }
        require(blocked, "unreviewed image rejects another overwrite");
        Describe(entry);
        MarkReviewed(ledger, entry);
        require(ReadRecords(ledger)[0].reviewed && MetadataFingerprint(entry.recovery.wstring()) == before &&
            (point == 1 ? !fs::exists(image) : MetadataFingerprint(image.wstring()) == entry.after),
            "review only changes the record and leaves all image paths intact");
    }
    const auto denied = directory / L"overwrite-journal-unavailable";
    fs::create_directories(denied / L"Data");
    std::ofstream(denied / L"Data" / L"journal") << "not a directory";
    const auto image = denied / L"source.png";
    WriteTestImage(image);
    const auto before = MetadataFingerprint(image.wstring());
    bool stopped = false;
    try { SaveMetadataOverwrite(image.wstring(), before, edit, false, 10, denied / L"Data" / L"backups.json"); }
    catch (...) { stopped = true; }
    require(stopped && MetadataFingerprint(image.wstring()) == before,
        "unavailable record directory stops save before changing the source");
}
