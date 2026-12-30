#include "../PhotoJournalTests.inl"
void RunMonitorTests(const fs::path& directory,std::ostream& report){
    auto require=[&](bool ok,const char* label){if(!ok)throw std::runtime_error(label);report<<"PASS: "<<label<<'\n';};
    Shutdown();auto folder=directory/L"monitor";auto input=folder/L"input",output=folder/L"output";fs::create_directories(input);fs::create_directories(output);testDataRoot=folder;
    struct Cleanup{~Cleanup(){Shutdown();testDataRoot.clear();}}cleanup;
    {
        JournalState previous;std::map<std::wstring,Pending> pending;Pending p;p.item.path=L"journal-test.png";p.item.state=L"待機";pending.emplace(p.item.path,p);
        Journal(pending,&previous);auto path=Data(L"stage3-journal.json");
        struct Guard{HANDLE h=INVALID_HANDLE_VALUE;~Guard(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}} held;
        held.h=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);require(held.h!=INVALID_HANDLE_VALUE,"v0.4.19 journal identity handle");
        auto identity=[](HANDLE h){BY_HANDLE_FILE_INFORMATION info{};if(!GetFileInformationByHandle(h,&info))winrt::throw_last_error();return std::make_pair(info.nFileIndexHigh,info.nFileIndexLow);};
        auto original=identity(held.h);Journal(pending,&previous);
        auto currentIdentity=[&]{HANDLE h=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);if(h==INVALID_HANDLE_VALUE)winrt::throw_last_error();auto id=identity(h);CloseHandle(h);return id;};
        require(currentIdentity()==original,"v0.4.19 unchanged journal does not replace file");
        auto priorRevision=ThumbnailCache::Key(path.wstring());CloseHandle(held.h);held.h=INVALID_HANDLE_VALUE;Sleep(20);
        Journal(pending,&previous,true);require(ThumbnailCache::Key(path.wstring())!=priorRevision,"v0.4.19 forced intent journal writes even unchanged content");
        pending.begin()->second.item.reason=L"changed";Journal(pending,&previous);require(Restore().begin()->second.item.reason==L"changed","v0.4.19 changed journal persists");
        fs::remove(path);Journal(pending,&previous);require(fs::exists(path)&&Restore().size()==1,"v0.4.19 deleted journal is recreated");
        {std::ofstream external(path,std::ios::binary|std::ios::trunc);external<<"external change";}Journal(pending,&previous);require(Restore().begin()->second.item.reason==L"changed","v0.4.19 external journal change is repaired");
        fs::remove(path);
    }
    auto logPath=folder/L"output_log_2026-10-10_12-00-00.txt";auto switchedLog=folder/L"output_log_2026_10_10-12-01-00.txt";fs::remove(switchedLog);{std::ofstream file(logPath,std::ios::trunc);}
    Config config;config.logFolder=folder.wstring();config.photoFolder=input.wstring();config.outputFolder=output.wstring();config.selectedLog.clear();config.autoRecord=true;config.graceSeconds=1;config.retrySeconds=15;config.ocrEnabled=true;
    {JsonObject legacy;legacy.Insert(L"version",JsonValue::CreateNumberValue(1));AtomicJson(Data(L"stage3-settings.json"),legacy);auto old=LoadConfig();require(!old.autoStart&&old.steamFolder.empty()&&!old.saveUserIds&&old.saveGroupIds,"v0.4.13 legacy person settings do not enable resident recording");auto save=config;save.autoStart=false;save.steamFolder=input.wstring();save.saveUserIds=true;save.saveGroupIds=false;SaveConfig(save);auto restored=LoadConfig();require(!restored.autoStart&&restored.steamFolder==input.wstring()&&restored.saveUserIds&&!restored.saveGroupIds,"v0.4.5 auto-start and F12 folder settings roundtrip");}
    auto priorBackups=ReadBackupLedger(Data(L"backups.json"));
    auto ignored=input/L"existing.png";fs::copy_file(directory.parent_path()/L"xmp-日本語.png",ignored,fs::copy_options::overwrite_existing);
    auto switchedPhoto=input/L"sub"/L"new-session.png",burstPhoto=input/L"sub"/L"burst-session.png";fs::remove(switchedPhoto);fs::remove(burstPhoto);
    auto fresh=input/L"sub"/L"fresh.png",destination=fresh;fs::create_directories(fresh.parent_path());fs::remove(fresh);fs::remove(folder/L"stage3-journal.json");
    {std::lock_guard<std::mutex> lock(mutex);stop=false;running=true;journalBlocked=false;recordingVrchatPresent=false;state=L"初期化";}thread=std::thread(Monitor,config,true);
    auto wait=[&](auto complete){auto deadline=GetTickCount64()+20000;while(!complete()){if(GetTickCount64()>deadline)throw std::runtime_error("Stage3 monitor timeout");std::this_thread::sleep_for(std::chrono::milliseconds(20));}};
    wait([]{std::lock_guard<std::mutex> lock(mutex);return state.find(L"ログ・写真監視中")!=std::wstring::npos;});
    auto lineTime=[](Time t){ULARGE_INTEGER u{};u.QuadPart=t*10000;FILETIME f{u.LowPart,u.HighPart};SYSTEMTIME utc{},s{};FileTimeToSystemTime(&f,&utc);SystemTimeToTzSpecificLocalTime(nullptr,&utc,&s);wchar_t text[32]{};swprintf_s(text,L"%04u.%02u.%02u %02u:%02u:%02u",s.wYear,s.wMonth,s.wDay,s.wHour,s.wMinute,s.wSecond);return std::wstring(text);};
    auto now=Now();{std::ofstream file(logPath,std::ios::app);file<<winrt::to_string(lineTime(now-10000)+L" Log - [Behaviour] Joining wrld_aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa:1\n"+lineTime(now-9000)+L" Log - [Behaviour] OnPlayerJoined A (usr_11111111-1111-1111-1111-111111111111)\n"+lineTime(now)+L" Log - [VRC Camera] Took screenshot to: "+fresh.wstring()+L"\n");}
    fs::copy_file(directory.parent_path()/L"sample.jpg",fresh,fs::copy_options::overwrite_existing);
    // Use a genuine PNG with no capture date, to exercise photo-log fallback.
    fs::copy_file(directory.parent_path()/L"writer-alpha.png",fresh,fs::copy_options::overwrite_existing);
    auto originalFingerprint=MetadataFingerprint(fresh.wstring());
    wait([&]{std::lock_guard<std::mutex> lock(mutex);return std::any_of(items.begin(),items.end(),[&](auto& item){return item.path==fresh.wstring()&&item.state==L"待機";});});
    {std::ofstream file(switchedLog);file<<winrt::to_string(lineTime(now-10000)+L" Log - [Behaviour] Joining wrld_aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa:2\n"+lineTime(now-9000)+L" Log - [Behaviour] OnPlayerJoined B (usr_22222222-2222-2222-2222-222222222222)\n"+lineTime(now)+L" Log - [VRC Camera] Took screenshot to: "+switchedPhoto.wstring()+L"\n");}
    {std::ofstream file(switchedLog,std::ios::app);file<<winrt::to_string(lineTime(now+1000)+L" Log - [VRC Camera] Took screenshot to: "+burstPhoto.wstring()+L"\n");}
    fs::copy_file(directory.parent_path()/L"writer-alpha.png",switchedPhoto,fs::copy_options::overwrite_existing);fs::copy_file(directory.parent_path()/L"writer-alpha.png",burstPhoto,fs::copy_options::overwrite_existing);
    wait([&]{std::lock_guard<std::mutex> lock(mutex);return std::any_of(items.begin(),items.end(),[&](auto& item){return item.path==fresh.wstring()&&item.state==L"完了";});});
    wait([&]{std::lock_guard<std::mutex> lock(mutex);return std::any_of(items.begin(),items.end(),[&](auto& item){return item.path==switchedPhoto.wstring()&&item.state==L"完了";});});
    wait([&]{std::lock_guard<std::mutex> lock(mutex);return std::any_of(items.begin(),items.end(),[&](auto& item){return item.path==burstPhoto.wstring()&&item.state==L"完了";});});
    require(ReadPhotoSummary(switchedPhoto.wstring()).values[10]==L"未観測"&&ReadPhotoSummary(burstPhoto.wstring()).values[9]==L"B"&&ReadPhotoSummary(burstPhoto.wstring()).values[10]==L"連写のため候補記録なし","v0.4.2 watcher first photo eligible and follow-up members only");
    Shutdown();require(ReadPhotoSummary(fresh.wstring()).values[9]==L"A"&&ReadPhotoSummary(switchedPhoto.wstring()).values[9]==L"B","v0.4.1 log switch preserves pending old session and records new session separately");
    require(fs::exists(destination)&&ReadPhotoSummary(ignored.wstring()).xmpDetail.find(L"InstanceMembers")==std::wstring::npos,"Stage3 monitor overwrites recursive addition and excludes initial baseline");
    auto backups=ReadBackupLedger(Data(L"backups.json"));require(std::any_of(backups.begin(),backups.end(),[&](const auto& backup){return backup.source==fs::absolute(fresh).wstring()&&backup.sourceFingerprint==originalFingerprint&&MetadataFingerprint(backup.path)==backup.fingerprint&&InspectEditable(backup.path).values[5].find(L"【AutoBackup】")!=std::wstring::npos;}),"Stage3 mandatory AB backup preserves original data with marker");
    require(std::count_if(backups.begin(),backups.end(),[&](auto& backup){return backup.source==fs::absolute(burstPhoto).wstring()&&std::none_of(priorBackups.begin(),priorBackups.end(),[&](auto& prior){return prior.path==backup.path;});})==1,"v0.4.2 burst photo creates one mandatory backup");
    require(Photos(input.wstring()).size()==4,"Stage3 excludes AB backups from photo detection");
    auto restored=Restore();require(restored.size()==3&&std::all_of(restored.begin(),restored.end(),[](const auto& pair){return pair.second.item.state==L"完了";}),"Stage3 journal restores completed file without duplicate processing");
    require(ReadPhotoSummary(destination.wstring()).xmpDetail.find(L"InstanceMembers")!=std::wstring::npos,"Stage3 monitor output contains structured participant record");
    {
        auto f12Folder=folder/L"f12";fs::create_directories(f12Folder);auto f12Log=folder/L"steam-output-log.txt";auto time=Now()/1000*1000;{std::ofstream file(f12Log);file<<winrt::to_string(lineTime(time-10000)+L" Log - [Behaviour] Joining or Creating Room: F12 test world\n"+lineTime(time-10000)+L" Log - [Behaviour] Joining wrld_aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa:3~group(grp_aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa)~groupAccessType(public)\n"+lineTime(time-9000)+L" Log - [Behaviour] OnPlayerJoined F12Member (usr_33333333-3333-3333-3333-333333333333)\n");}
        config.ocrEnabled=false;config.photoFolder=config.steamFolder=f12Folder.wstring();config.selectedLog=f12Log.wstring();fs::remove(Data(L"stage3-journal.json"));{std::lock_guard<std::mutex> lock(mutex);stop=false;running=true;journalBlocked=false;recordingVrchatPresent=false;state=L"初期化";}thread=std::thread(Monitor,config,true);wait([]{std::lock_guard<std::mutex> lock(mutex);return state.find(L"ログ・写真監視中")!=state.npos;});
        time=Now()/1000*1000;auto stampText=lineTime(time);std::replace(stampText.begin(),stampText.end(),L'.',L'-');std::replace(stampText.begin(),stampText.end(),L' ',L'_');std::replace(stampText.begin(),stampText.end(),L':',L'-');auto photo=f12Folder/(L"VRChat_"+stampText+L".000_640x240.png");fs::copy_file(directory.parent_path()/L"writer-alpha.png",photo,fs::copy_options::overwrite_existing);ULARGE_INTEGER stamp{};stamp.QuadPart=time*10000;FILETIME fileTime{stamp.LowPart,stamp.HighPart};auto h=CreateFileW(photo.c_str(),FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);require(h!=INVALID_HANDLE_VALUE&&SetFileTime(h,nullptr,nullptr,&fileTime),"F12 monitor fixture timestamp");CloseHandle(h);auto original=MetadataFingerprint(photo.wstring());
        wait([&]{std::lock_guard<std::mutex> lock(mutex);return std::any_of(items.begin(),items.end(),[&](auto&i){return i.path==photo.wstring()&&i.state==L"完了";});});ToggleRecording();wait([]{return !Recording();});require(manualStopped&&!autoManaged&&!Recording(),"v0.4.5 manual stop suppresses automatic restart");manualStopped=false;auto summary=ReadPhotoSummary(photo.wstring());require(summary.xmpDetail.find(L"OCR無効")!=summary.xmpDetail.npos&&summary.values[10]==L"未観測","v0.4.13 OCR OFF saves F12 log information without recognition wait");require(summary.values[9]==L"F12Member"&&summary.xmpDetail.find(L"screenshot-filename")!=summary.xmpDetail.npos,"v0.4.5 F12 same-folder no-camera-log monitor saves inferred participants");require(summary.values[5]==L"F12 test world"&&summary.values[6]==L"wrld_aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa"&&GroupIds(summary.values[8]).size()==1&&summary.xmpDetail.find(L"UserId")==summary.xmpDetail.npos,"v0.4.8 monitor fills world/group and omits IDs by default");auto ledger=ReadBackupLedger(Data(L"backups.json"));require(std::any_of(ledger.begin(),ledger.end(),[&](auto& b){return b.source==fs::absolute(photo).wstring()&&b.sourceFingerprint==original&&MetadataFingerprint(b.path)==b.fingerprint&&InspectEditable(b.path).values[5].find(L"【AutoBackup】")!=std::wstring::npos;}),"v0.4.5 F12 monitor mandatory backup matches original");
    }
    {
        Shutdown();auto priorMode=app.residentMode,priorOcr=app.residentOcr;auto priorFixture=processFixture;auto priorCreation=creationFixture;
        struct CleanupResident{bool mode,ocr;std::function<std::vector<DWORD>()> processes;std::function<ULONGLONG(DWORD)> creation;~CleanupResident(){Shutdown();app.residentMode=mode;app.residentOcr=ocr;processFixture=processes;creationFixture=creation;manualStopped=false;autoManaged=false;autoProcess=0;autoCreated=0;suppressedProcess=0;suppressedCreated=0;}} guard{priorMode,priorOcr,priorFixture,priorCreation};
        auto isolated=folder/L"resident";fs::create_directories(isolated/L"photos");Config c;c.logFolder=isolated.wstring();c.photoFolder=(isolated/L"photos").wstring();SaveConfig(c);std::ofstream(isolated/L"output_log_2026_10_11-00-00-00.txt");fs::remove(Data(L"stage3-journal.json"));
        auto fixture=std::make_shared<std::pair<std::mutex,std::vector<DWORD>>>();auto setIds=[fixture](std::vector<DWORD> value){std::lock_guard<std::mutex> lock(fixture->first);fixture->second=std::move(value);};ULONGLONG lifetime=1;processFixture=[fixture]{std::lock_guard<std::mutex> lock(fixture->first);return fixture->second;};creationFixture=[&](DWORD){return lifetime;};app.residentMode=false;app.residentOcr=false;manualStopped=false;
        setIds({123});ResidentTick();require(!Recording(),"v0.4.13 resident OFF does not start for detected VRChat");app.residentMode=true;setIds({123,456});ResidentTick();require(!Recording(),"v0.4.13 multiple processes hold automatic start");
        setIds({123});ResidentTick();require(Recording()&&!RecordingOcr(),"v0.4.13 single process starts recording with OCR OFF");
        app.residentOcr=true;require(!RecordingOcr(),"v0.4.13 OCR option applies on next start only");app.residentOcr=false;
        ToggleRecording();wait([]{return !Recording();});ResidentTick();require(!Recording(),"v0.4.13 manual stop suppresses same process lifetime");
        ++lifetime;ResidentTick();require(Recording(),"v0.4.13 reused PID with new creation time starts new recording");
        setIds({});ResidentTick();wait([]{return !Recording();});require(!Recording(),"v0.4.13 process exit requests asynchronous safe stop");
        setIds({123});++lifetime;ResidentTick();require(Recording(),"v0.4.13 later VRChat launch restarts recording");app.residentMode=false;ResidentTick();require(Recording(),"v0.4.13 disabling resident mode preserves manual recording");Shutdown();
    }

}
void RunMonitorUiTests(const fs::path& folder, std::ostream& report, const std::function<void(HWND)>& capture) {
    struct Restore {
        fs::path path;
        ~Restore() { testDataRoot = std::move(path); }
    } restore{testDataRoot};
    testDataRoot = folder / L"v048-ui-settings";
    fs::create_directories(testDataRoot);
    CheckRecordingSettingsDialog(folder, capture);
    report << "PASS: recording settings checkbox defaults and save roundtrip\n";
}

int RecordingSettingsTest() {
    const auto root = AppDirectory();
    TestReport report(root / L"recording-settings-result.txt");
    try {
        RunMonitorUiTests(root, report, [](HWND) {});
        WriteTestImage(root / L"xmp-日本語.png");
        WriteTestImage(root / L"sample.jpg");
        WriteTestImage(root / L"writer-alpha.png");
        const auto fixture = root / L"monitor-check";
        fs::create_directories(fixture);
        RunMonitorTests(fixture, report);
        report << "ALL PASSED\n";
        return 0;
    } catch (const std::exception& error) {
        report << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
