void CaptureV0412Ui(const fs::path&,HWND);
void RunSevenZipSettingsTests(const fs::path& root,std::ostream& report){
    auto check=[&](bool ok,const char* text){if(!ok)throw std::runtime_error(text);report<<"PASS: "<<text<<std::endl;};
    check(root.filename()==L"self-test-data","7zip tests write only to the redirected test root");
    auto defaults=Parse("");check(!defaults.enabled&&!defaults.encrypted&&!defaults.seven&&defaults.level==5,"7zip missing settings default OFF ZIP normal");
    SevenZipOptions options;options.enabled=true;options.seven=true;options.encrypted=true;options.encryptNames=true;options.executable=L"E:\\UserApplications\\7-Zip\\7z.exe";
    check(Parse(Serialize(options)).encryptNames,"7zip option serialization roundtrip");bool rejected=false;try{Parse(R"({"version":1,"level":2})");}catch(...){rejected=true;}check(rejected,"unsupported compression level rejected");
    std::atomic<bool> cancel{false};auto version=ProbeSevenZip(options,cancel);check(version.find(L"7-Zip ")!=std::wstring::npos,"provided 7z.exe and related DLL load successfully");report<<"INFO: "<<winrt::to_string(version)<<std::endl;
    cancel=true;rejected=false;try{ProbeSevenZip(options,cancel);}catch(...){rejected=true;}check(rejected,"owned 7zip process cancels and exits");cancel=false;
    auto folder=root/(L"7zip-settings-"+std::to_wstring(GetTickCount64()));fs::create_directories(folder);WriteSettingsSection(folder,L"ocr",R"({"version":1,"fps":5})");WriteSettingsSection(folder,L"export",Serialize(options));bool legacy=false;check(Parse(ReadSettingsSection(folder,L"export",L"",legacy)).enabled&&ReadSettingsSection(folder,L"ocr",L"",legacy).find("fps")!=std::string::npos,"export section coexists with OCR without separate JSON");
    WriteSettingsSection(AppDirectory(),L"export",Serialize(defaults));loadedFile.clear();GetSevenZipOptions();
    struct Restore {~Restore(){try{WriteSettingsSection(AppDirectory(),L"export",Serialize(SevenZipOptions{}));applied={};loadedFile=app.settings;Erase(password);}catch(...){}}} restore;
    const std::wstring synthetic=L" 検証 Pass &^%\"末尾 ";
    auto show=[&](DialogState& state){struct Template{DLGTEMPLATE d;WORD menu,cls,title;}t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_VSCROLL|DS_MODALFRAME|DS_CENTER,0,0,0,0,320,260},0,0,0};DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.d,app.window,Dialog,reinterpret_cast<LPARAM>(&state));if(state.error)std::rethrow_exception(state.error);};
    DialogState state;state.value=options;state.secret=synthetic;state.inspect=[&](HWND h){
        check(IsWindowEnabled(GetDlgItem(h,Names))&&SendDlgItemMessageW(h,Pass,EM_GETPASSWORDCHAR,0,0)!=0,"7z encrypted names enabled and password masked");
        SetDlgItemTextW(h,Confirm,L"mismatch");SendMessageW(h,WM_COMMAND,IDOK,0);check(!state.busy&&Text(GetDlgItem(h,Message)).find(L"一致")!=std::wstring::npos,"password mismatch blocks application");SetDlgItemTextW(h,Confirm,synthetic.c_str());
        SendDlgItemMessageW(h,Format,CB_SETCURSEL,0,0);SendMessageW(h,WM_COMMAND,MAKEWPARAM(Format,CBN_SELCHANGE),0);SendMessageW(h,WM_COMMAND,IDOK,0);check(!state.busy&&Text(GetDlgItem(h,Message)).find(L"半角")!=std::wstring::npos,"ZIP rejects Unicode password before launching compression");SendDlgItemMessageW(h,Format,CB_SETCURSEL,1,0);SendMessageW(h,WM_COMMAND,MAKEWPARAM(Format,CBN_SELCHANGE),0);CheckDlgButton(h,Names,BST_CHECKED);
        CaptureV0412Ui(root/L"export-settings.png",h);
        RECT bounds{0,0,480+GetSystemMetrics(SM_CXVSCROLL),320};AdjustWindowRectEx(&bounds,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,0);SetWindowPos(h,nullptr,0,0,bounds.right-bounds.left,bounds.bottom-bounds.top,SWP_NOMOVE|SWP_NOZORDER);SendMessageW(h,WM_VSCROLL,SB_BOTTOM,0);RECT footer{},client{};GetWindowRect(GetDlgItem(h,IDOK),&footer);MapWindowPoints(nullptr,h,reinterpret_cast<POINT*>(&footer),2);GetClientRect(h,&client);check(client.right>=480&&client.bottom>=320&&footer.bottom<=client.bottom,"resizable export settings minimum and fixed footer");CaptureV0412Ui(root/L"export-settings-minimum.png",h);SendMessageW(h,WM_COMMAND,IDOK,0);
    };show(state);check(GetSevenZipOptions().enabled&&password==synthetic,"settings apply after asynchronous 7zip probe");
    std::ifstream file(app.settings,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(file)),{});file.close();check(bytes.find(winrt::to_string(synthetic))==std::string::npos,"password not serialized into settings JSON");
    DialogState discard;discard.value=applied;discard.secret=password;discard.inspect=[&](HWND h){SendMessageW(h,WM_COMMAND,Defaults,0);SendMessageW(h,WM_COMMAND,IDCANCEL,0);};show(discard);check(applied.enabled&&password==synthetic,"cancel discards default restoration and password edits");
    loadedFile.clear();GetSevenZipOptions();check(applied.encrypted&&password.empty(),"settings reload retains encryption requirement but clears secret");
    DialogState reset;reset.value=applied;reset.inspect=[&](HWND h){SendMessageW(h,WM_COMMAND,Defaults,0);SendMessageW(h,WM_COMMAND,IDOK,0);};show(reset);check(!GetSevenZipOptions().enabled&&!applied.encrypted&&password.empty(),"defaults apply restores OFF and erases secret");
}
