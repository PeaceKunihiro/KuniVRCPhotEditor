namespace {
void CreateNewerMarkerFixture(const fs::path& source,const fs::path& target,unsigned patch){
    auto image=LoadLibraryExW(source.c_str(),nullptr,LOAD_LIBRARY_AS_DATAFILE|LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if(!image)winrt::throw_last_error();
    WORD language=0;
    EnumResourceLanguagesW(image,RT_VERSION,MAKEINTRESOURCEW(1),
        [](HMODULE,LPCWSTR,LPCWSTR,WORD id,LONG_PTR output)->BOOL{
            *reinterpret_cast<WORD*>(output)=id;return FALSE;
        },reinterpret_cast<LONG_PTR>(&language));
    auto resource=FindResourceExW(image,RT_VERSION,MAKEINTRESOURCEW(1),language);
    auto data=static_cast<const BYTE*>(LockResource(LoadResource(image,resource)));
    auto length=SizeofResource(image,resource);
    std::vector<BYTE> version;
    if(data&&length)version.assign(data,data+length);
    FreeLibrary(image);
    VS_FIXEDFILEINFO* fixed=nullptr;
    UINT size=0;
    if(version.empty()||!VerQueryValueW(version.data(),L"\\",reinterpret_cast<void**>(&fixed),&size)||size<sizeof(*fixed))
        throw std::runtime_error("Missing version fixture resource");
    fixed->dwProductVersionLS=MAKELONG(0,patch);
    fixed->dwFileVersionLS=fixed->dwProductVersionLS;
    fs::copy_file(source,target);
    HANDLE update=BeginUpdateResourceW(target.c_str(),FALSE);
    if(!update)winrt::throw_last_error();
    if(!UpdateResourceW(update,RT_VERSION,MAKEINTRESOURCEW(1),language,version.data(),DWORD(version.size()))){
        auto error=GetLastError();EndUpdateResourceW(update,TRUE);winrt::throw_hresult(HRESULT_FROM_WIN32(error));
    }
    if(!EndUpdateResourceW(update,FALSE))winrt::throw_last_error();
}
bool LaunchWithoutForwarding(const fs::path& exe,const fs::path& root){
    auto child=Launch(exe,L"",root);
    Handle process(child.hProcess),thread(child.hThread);
    struct WindowSearch {DWORD pid;HWND main=nullptr;};
    WindowSearch found{child.dwProcessId};
    auto deadline=GetTickCount64()+15000;
    do{
        EnumWindows([](HWND window,LPARAM context)->BOOL{
            auto& result=*reinterpret_cast<WindowSearch*>(context);
            DWORD owner=0;GetWindowThreadProcessId(window,&owner);
            wchar_t cls[64]{};
            if(owner==result.pid&&IsWindowVisible(window)&&GetClassNameW(window,cls,64)&&wcscmp(cls,L"KuniVRCPhotEditor")==0){
                result.main=window;return FALSE;
            }
            return TRUE;
        },reinterpret_cast<LPARAM>(&found));
        if(found.main){
            PostMessageW(found.main,WM_CLOSE,0,0);
            if(WaitForSingleObject(process.h,15000)==WAIT_OBJECT_0)return true;
            break;
        }
    }while(GetTickCount64()<deadline&&WaitForSingleObject(process.h,50)==WAIT_TIMEOUT);
    if(WaitForSingleObject(process.h,0)==WAIT_TIMEOUT)TerminateProcess(process.h,1);
    return false;
}
}
void RunSelfUpdateTests(const fs::path& folder,std::ostream& report){
    auto check=[&](bool good,const char* text){if(!good)throw std::runtime_error(text);report<<"PASS: "<<text<<std::endl;};
    auto exe=ModulePath();
    const auto packageName=L"KuniVRCPhotEditor_v" KUNI_VERSION_TEXT L".exe";
    if(exe.filename()!=packageName){
        auto validation=folder/packageName;
        fs::copy_file(exe,validation);
        exe=std::move(validation);
    }
    auto version=FileVersion(exe);
    bool sameRefused=false;try{PrepareSelfUpdate(exe);}catch(...){sameRefused=true;}check(sameRefused,"self update refuses the current version");
    check(version==KUNI_VERSION_TEXT,"current executable passes x64, filename, version and license validation");
    auto invalid=folder/L"invalid-update.exe";WriteUpdateFile(invalid,"not a PE");bool rejected=false;
    try{FileVersion(invalid);}catch(...){rejected=true;}
    check(rejected,"invalid update executable is refused");
    auto mismatched=folder/L"KuniVRCPhotEditor_v999.0.0.exe";fs::copy_file(exe,mismatched);
    rejected=false;try{FileVersion(mismatched);}catch(...){rejected=true;}
    check(rejected,"renamed executable with a different embedded version is refused");
    fs::remove(mismatched);
    auto direct=folder/(L"direct-start-"+UpdateId());
    fs::create_directories(direct/L"Data");
    auto chosen=direct/exe.filename();
    fs::copy_file(exe,chosen);
    auto saved=JsonObject::Parse(LR"({"version":4})");
    saved.Insert(L"updateAttemptUtc",JsonValue::CreateNumberValue(double(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count())));
    WriteUpdateFile(direct/L"Data"/L"settings.json",winrt::to_string(saved.Stringify()));
    auto parts=VersionParts(version);
    auto newerVersion=std::to_wstring(parts[0])+L"."+std::to_wstring(parts[1])+L"."+std::to_wstring(parts[2]+1);
    auto newer=direct/(L"KuniVRCPhotEditor_v"+newerVersion+L".exe");
    CreateNewerMarkerFixture(exe,newer,parts[2]+1);
    check(FileVersion(newer)==newerVersion,"forwarding fixture targets a validated newer executable");
    JsonObject forwarding;
    forwarding.Insert(L"file",JsonValue::CreateStringValue(newer.filename().wstring()));
    forwarding.Insert(L"version",JsonValue::CreateStringValue(newerVersion));
    forwarding.Insert(L"digest",JsonValue::CreateStringValue(UpdateDigest(newer.wstring())));
    auto marker=direct/L"Data"/L"current-version.json";
    auto validMarker=winrt::to_string(forwarding.Stringify());
    WriteUpdateFile(marker,validMarker);
    check(LaunchWithoutForwarding(chosen,direct)&&Bytes(marker)==validMarker,
        "normal launch starts the chosen executable with a valid newer marker");
    WriteUpdateFile(marker,"malformed marker");
    check(LaunchWithoutForwarding(chosen,direct)&&Bytes(marker)=="malformed marker",
        "normal launch ignores and preserves an invalid marker");
    for(auto mode:{L"success",L"normal",L"digest",L"existing",L"startup",L"cancel",L"other"}){
        auto root=folder/(L"self-update-"+std::wstring(mode)+UpdateId());auto stage=root/L"Data"/L"Updates"/UpdateId();
        fs::create_directories(stage);
        auto old=root/L"KuniVRCPhotEditor_v0.7.1.exe",target=root/exe.filename();
        fs::copy_file(exe,old);fs::copy_file(exe,stage/old.filename());fs::copy_file(exe,stage/exe.filename());
        WriteUpdateFile(root/L"Data"/L"settings.json",R"({"version":4,"recording":{"version":1,"saveUserIds":true},"ocr":{"version":1,"fps":5,"seconds":10,"showHighPrecision":true}})");
        WriteUpdateFile(root/L"THIRD_PARTY_NOTICES.md","old license");
        ExtractNotices(stage/exe.filename(),stage);
        JsonObject json;
        json.Insert(L"old",JsonValue::CreateStringValue(old.filename().wstring()));
        json.Insert(L"new",JsonValue::CreateStringValue(exe.filename().wstring()));
        json.Insert(L"version",JsonValue::CreateStringValue(version));
        json.Insert(L"digest",JsonValue::CreateStringValue(mode==std::wstring(L"digest")?L"bad":UpdateDigest((stage/exe.filename()).wstring())));
        json.Insert(L"helperDigest",JsonValue::CreateStringValue(UpdateDigest((stage/old.filename()).wstring())));
        json.Insert(L"state",JsonValue::CreateStringValue(L"prepared"));
        json.Insert(L"test",JsonValue::CreateBooleanValue(true));
        json.Insert(L"probe",JsonValue::CreateBooleanValue(mode!=std::wstring(L"normal")));
        json.Insert(L"failStartup",JsonValue::CreateBooleanValue(mode==std::wstring(L"startup")));
        json.Insert(L"cancelTest",JsonValue::CreateBooleanValue(mode==std::wstring(L"cancel")));
        auto file=stage/L"job.json";WriteUpdateFile(file,winrt::to_string(json.Stringify()));
        if(mode==std::wstring(L"existing"))WriteUpdateFile(target,"existing target");
        if(mode==std::wstring(L"normal")){
            auto saved=UpdateJson(root/L"Data"/L"settings.json");saved.Insert(L"updateAttemptUtc",JsonValue::CreateNumberValue(double(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count())));WriteUpdateFile(root/L"Data"/L"settings.json",winrt::to_string(saved.Stringify()));
        }
        auto settings=Bytes(root/L"Data"/L"settings.json");
        PROCESS_INFORMATION held{};
        if(mode==std::wstring(L"other")){
            held=Launch(old,L"--update-test-hold "+std::wstring(1,wchar_t(34))+file.wstring()+wchar_t(34),root);
            auto end=GetTickCount64()+10000;while(!fs::exists(stage/L"hold-ready")&&GetTickCount64()<end)Sleep(50);
            check(fs::exists(stage/L"hold-ready"),"second instance fixture is ready");
        }
        auto parent=Launch(old,L"--update-test-parent \""+file.wstring()+L"\"",root);Handle process(parent.hProcess),thread(parent.hThread);
        check(WaitForSingleObject(process.h,20000)==WAIT_OBJECT_0,"fixture parent finishes");
        auto end=GetTickCount64()+30000;std::wstring state;
        do{Sleep(100);state=UpdateJson(file).GetNamedString(L"state");}while(state!=L"complete"&&state!=L"failed"&&state!=L"cancelled"&&GetTickCount64()<end);
        if(held.hProcess){WriteUpdateFile(stage/L"hold-release","release");check(WaitForSingleObject(held.hProcess,10000)==WAIT_OBJECT_0,"second fixture instance exits");CloseHandle(held.hProcess);CloseHandle(held.hThread);}
        check(state==L"complete"||state==L"failed"||state==L"cancelled","helper reaches a terminal state");
        if(mode==std::wstring(L"normal")){
            auto saved=UpdateJson(root/L"Data"/L"settings.json");check(state==L"complete"&&saved.GetNamedObject(L"recording").GetNamedBoolean(L"saveUserIds")&&saved.GetNamedObject(L"ocr").GetNamedBoolean(L"showHighPrecision"),"real UI startup confirms the update and preserves recording and OCR settings");
            auto journal=UpdateJson(file);DWORD pid=DWORD(journal.GetNamedNumber(L"childPid"));Handle child(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid));
            check(bool(child.h),"confirmed UI process is available");
            wchar_t childPath[32768]{};DWORD size=32768;check(QueryFullProcessImageNameW(child.h,0,childPath,&size)&&fs::path(childPath)==target,"test closes only the installed fixture process");
            EnumWindows([](HWND window,LPARAM data)->BOOL{DWORD owner=0;GetWindowThreadProcessId(window,&owner);if(owner==DWORD(data))PostMessageW(window,WM_CLOSE,0,0);return TRUE;},LPARAM(pid));
            check(WaitForSingleObject(child.h,20000)==WAIT_OBJECT_0,"updated UI shuts down normally");
            continue;
        }
        check(Bytes(root/L"Data"/L"settings.json")==settings&&fs::exists(old),"old executable and all saved settings survive");
        if(mode==std::wstring(L"success")){
            check(state==L"complete"&&fs::exists(stage/L"startup-ok")&&UpdateDigest(target.wstring())==UpdateDigest(exe.wstring()),"helper installs, launches and confirms the new executable");
            check(!fs::exists(root/L"Data"/L"current-version.json"),"successful update does not publish a legacy forwarding marker");
            auto marker=root/L"Data"/L"current-version.json";WriteUpdateFile(marker,"malformed legacy marker");
            auto journal=ReadJob(file);JobState(journal,L"installing");
            RecoverUpdates(root);
            check(!fs::exists(target)&&Bytes(root/L"THIRD_PARTY_NOTICES.md")=="old license","interrupted installation recovers owned files and notices");
            check(Bytes(marker)=="malformed legacy marker"&&UpdateJson(file).GetNamedString(L"state")==L"recovered","legacy marker is preserved and cannot block recovery");
        }else{
            check(state!=L"complete","failure or cancelled exit never reports completion");
            if(mode==std::wstring(L"existing"))check(Bytes(target)=="existing target","existing target is never overwritten");
            else check(!fs::exists(target),"failed update leaves no installed executable");
            check(Bytes(root/L"THIRD_PARTY_NOTICES.md")=="old license","failure preserves the previous license file");
        }
        report<<"INFO: update fixture "<<winrt::to_string(mode)<<" state="<<winrt::to_string(state)<<std::endl;
    }
}
