int ObservationTest(){
    auto directory=AppDirectory()/L"observation";
    fs::create_directories(directory);
    TestReport report(directory/L"result.txt");
    try{
        ObservationStore store;
        auto join=ObservationEvent(L"2026.11.28 02:11:37 Log - [Behaviour] OnPlayerJoined Name (usr_12345678-abcd-1234-abcd-123456789abc)",store);
        if(join.find(L"-join-Name&usr_")==std::wstring::npos)throw std::runtime_error("join parse");
        auto movie=ObservationEvent(L"2026.11.28 02:11:38 Log - [Video Playback] Attempting to load URL https://example.com/video",store);
        if(movie.find(L"-movie-https://example.com/video")==std::wstring::npos)throw std::runtime_error("movie parse");
        if(!ObservationEvent(L"2026.11.28 02:11:38 Log - unrelated https://example.com/",store).empty())throw std::runtime_error("unrelated URL");
        store.events={"old","new"};store.bytes=10;SaveObservation(directory,store,5);
        if(store.events.size()!=1||store.events.front()!="new")throw std::runtime_error("oldest eviction");
        auto logs=directory/L"logs";fs::create_directories(logs);
        auto log=logs/L"output_log_2026-11-28_02-00-00.txt";
        {std::ofstream out(log,std::ios::trunc);out<<"2026.11.28 02:10:00 Log - [Behaviour] OnPlayerJoined Old\n";}
        observationStore={};
        ReadObservation(directory,logs,100000,true,true);
        {std::ofstream out(log,std::ios::app);out<<"2026.11.28 02:11:37 Log - [Behaviour] OnPlayerJoined Current\n";}
        auto shown=ReadObservation(directory,logs,100000,false,true);
        if(shown.text.find(L"Current")==std::wstring::npos||shown.text.find(L"Old")!=std::wstring::npos)throw std::runtime_error("start baseline and incremental read");
        auto before=observationStore.events.size();
        ReadObservation(directory,logs,100000,false,true);
        if(observationStore.events.size()!=before)throw std::runtime_error("duplicate read");
        {std::ofstream out(log,std::ios::app);out<<"2026.11.28 02:12:37 Log - [Behaviour] OnPlayerLeft Current\n";}
        ReadObservation(directory,logs,100000,false,false);
        if(observationStore.events.size()!=before)throw std::runtime_error("OFF read");
        ReadObservation(directory,logs,100000,true,true);
        if(observationStore.events.size()!=before)throw std::runtime_error("resume baseline");
        auto migration=directory/(L"migration-"+std::to_wstring(GetTickCount64()));
        fs::create_directories(migration/L"MetadataDB");
        {std::ofstream out(migration/L"MetadataDB"/L"fixture.txt");out<<"preserve";}
        auto originalSettings=SerializeViewerSettings(ViewerSettings{});
        {std::ofstream out(migration/L"settings.json",std::ios::binary);out<<originalSettings;}
        auto migratedSettings=SettingsDataFile(migration);
        if(migratedSettings!=migration/L"Data"/L"settings.json"||fs::exists(migration/L"settings.json"))throw std::runtime_error("settings migration path");
        auto originalPath=app.settings;
        app.settings=migratedSettings;
        bool basePreserved=AppDirectory()==migration;
        app.settings=originalPath;
        if(!basePreserved)throw std::runtime_error("application base remains outside Data");
        std::ifstream settingsInput(migratedSettings,std::ios::binary);
        std::string restored((std::istreambuf_iterator<char>(settingsInput)),{});
        settingsInput.close();
        if(restored!=originalSettings)throw std::runtime_error("settings bytes preserved");
        bool legacy=false;
        WriteSettingsSection(migration,L"ocr",R"({"version":1,"fps":7})");
        auto section=ReadSettingsSection(migration,L"ocr",L"",legacy);
        if(section.find("fps")==std::string::npos)throw std::runtime_error("unified sections use Data settings");
        auto moved=RuntimeDataDirectory(migration,L"MetadataDB");
        if(moved!=migration/L"Data"/L"MetadataDB"||!fs::exists(moved/L"fixture.txt")||fs::exists(migration/L"MetadataDB"))throw std::runtime_error("directory migration");
        fs::create_directories(migration/L"Observation");
        {std::ofstream out(migration/L"Observation"/L"events.txt");out<<"event";}
        auto eventFile=ObservationDataFile(migration);
        if(eventFile!=migration/L"Data"/L"observation-events.txt"||fs::file_size(eventFile)!=5)throw std::runtime_error("event migration");
        auto conflict=migration/L"conflict";fs::create_directories(conflict/L"MetadataDB");fs::create_directories(conflict/L"Data"/L"MetadataDB");
        if(RuntimeDataDirectory(conflict,L"MetadataDB")!=conflict/L"MetadataDB"||!fs::exists(conflict/L"Data"/L"MetadataDB"))throw std::runtime_error("migration conflict preservation");
        report<<"ALL PASSED\n";return 0;
    }catch(const winrt::hresult_error& e){report<<"FAIL HRESULT: "<<std::hex<<static_cast<unsigned>(e.code())<<std::endl;return 1;}
    catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';return 1;}
}

void CaptureV0412Ui(const fs::path&,HWND);
int ObservationUiTest(){
    TestReport report(AppDirectory()/L"observation-ui-result.txt");
    try{
        if(TabCtrl_GetItemCount(app.metadataTabs)!=4||SendMessageW(observationMode,CB_GETCURSEL,0,0)!=0)throw std::runtime_error("initial observation OFF tab");
        RunBackupStorageTests(AppDirectory(),report);
        auto pump=[](){MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}};
        auto wait=[&](auto ready){auto until=GetTickCount64()+15000;while(!ready()){pump();if(GetTickCount64()>until)throw std::runtime_error("v0613 preview timeout");Sleep(10);}};
        OpenFolder((AppDirectory()/L"v0613-backup").wstring());wait([&]{return !app.folderPending;});auto source=std::find(app.files.begin(),app.files.end(),(AppDirectory()/L"v0613-backup"/L"source.png").wstring());if(source==app.files.end())throw std::runtime_error("v0613 selected source");
        TabCtrl_SetCurSel(app.metadataTabs,3);LayoutSideView();Select(int(source-app.files.begin()),false);wait([&]{return app.metadataReady;});if(!app.previewPixels.data.empty())throw std::runtime_error("hidden preview allocates no display image");if(!IsWindowEnabled(app.editButton))throw std::runtime_error("metadata editing remains available without preview");
        TabCtrl_SetCurSel(app.metadataTabs,0);LayoutSideView();wait([&]{return !app.previewPixels.data.empty()&&app.previewDedicated;});TabCtrl_SetCurSel(app.metadataTabs,2);LayoutSideView();if(!app.previewPixels.data.empty())throw std::runtime_error("tab change releases preview");
        TabCtrl_SetCurSel(app.metadataTabs,0);LayoutSideView();wait([&]{return !app.previewPixels.data.empty();});
        report<<"PASS: v0613 hidden selection keeps editing, releases pixels and restores current preview"<<std::endl;
        auto old=app.layout;app.layout=L"right";
        const std::wstring user=L"usr_12345678-abcd-1234-abcd-123456789abc";
        auto sample=L"02:11:38 movie https://example.com/"+user+L"?long=abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz"+L"\r\n"+
            L"02:11:37 join Name&"+user+L"\r\n"+
            L"02:11:36 leave Name&"+user+L"\r\n"+
            L"02:11:35 world World&wrld_example\r\n"+
            L"02:11:34 other Other\r\n";
        app.observationAuto=true;app.observationAutoFrequency=2;observationSuppressed={};ObservationAutoState({{123,100}});if(SendMessageW(observationMode,CB_GETCURSEL,0,0)!=2)throw std::runtime_error("auto starts high");
        SendMessageW(observationMode,CB_SETCURSEL,0,0);ObservationCommand(MAKEWPARAM(ObservationMode,CBN_SELCHANGE));ObservationAutoState({{123,100}});if(SendMessageW(observationMode,CB_GETCURSEL,0,0)!=0)throw std::runtime_error("manual stop suppression");
        ObservationAutoState({{123,101}});if(SendMessageW(observationMode,CB_GETCURSEL,0,0)!=2)throw std::runtime_error("PID reuse session restarts");ObservationAutoState({});if(SendMessageW(observationMode,CB_GETCURSEL,0,0)!=0)throw std::runtime_error("automatic stop");app.observationAuto=false;observationSuppressed={};
        for(auto layout:{L"right",L"left",L"bottom"}){app.layout=layout;for(int tab=0;tab<4;++tab){TabCtrl_SetCurSel(app.metadataTabs,tab);LayoutSideView();if(bool(GetWindowLongPtrW(app.preview,GWL_STYLE)&WS_VISIBLE)!=(tab<2))throw std::runtime_error("preview visibility by tab");}}
        app.layout=L"right";
        RenderObservation(sample,true);
        auto displayed=sample;displayed.erase(std::remove(displayed.begin(),displayed.end(),wchar_t(10)),displayed.end());
        auto colorAt=[&](const std::wstring& value,COLORREF expected,size_t from=0){
            auto index=displayed.find(value,from);
            if(index==std::wstring::npos)throw std::runtime_error("colored span missing");
            CHARRANGE range{LONG(index),LONG(index+1)};
            SendMessageW(observationText,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&range));
            CHARFORMAT2W format{};format.cbSize=sizeof(format);
            SendMessageW(observationText,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
            if(format.crTextColor!=expected)throw std::runtime_error("span color mismatch: "+winrt::to_string(value)+" actual="+std::to_string(format.crTextColor)+" expected="+std::to_string(expected));
            return index;
        };
        colorAt(L"join",RGB(0,0,205));colorAt(L"leave",RGB(128,0,0));
        colorAt(L"world",RGB(0,100,0));colorAt(L"movie",RGB(0,0,0));colorAt(L"other",RGB(0,0,0));
        colorAt(L"https://",RGB(100,149,237));
        colorAt(user,RGB(100,149,237));
        colorAt(user,RGB(154,205,50),displayed.find(L"join"));
        if(displayed.find(L"02:11:37 join ")==std::wstring::npos)throw std::runtime_error("spaced display format");
        CHARRANGE before{};SendMessageW(observationText,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&before));
        SendMessageW(observationWrapButton,BM_CLICK,0,0);
        if(app.observationWrap)throw std::runtime_error("wrap OFF");
        CHARRANGE after{};SendMessageW(observationText,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&after));
        if(before.cpMin!=after.cpMin||before.cpMax!=after.cpMax)throw std::runtime_error("wrap selection preservation");
        SendMessageW(observationWrapButton,BM_CLICK,0,0);
        if(!app.observationWrap)throw std::runtime_error("wrap ON");
        ViewerSettings wrapSettings;wrapSettings.observationWrap=false;
        if(ParseViewerSettings(SerializeViewerSettings(wrapSettings)).observationWrap)throw std::runtime_error("wrap setting persistence");
        SetWindowPos(app.side,nullptr,0,0,180,400,SWP_NOMOVE|SWP_NOZORDER);
        LayoutSideView();
        if(!(GetWindowLongPtrW(app.sideSelector,GWL_STYLE)&WS_VISIBLE)||SendMessageW(app.sideSelector,CB_GETCOUNT,0,0)!=4)throw std::runtime_error("narrow dropdown");
        SendMessageW(app.sideSelector,CB_SETCURSEL,3,0);
        SendMessageW(app.side,WM_COMMAND,MAKEWPARAM(2690,CBN_SELCHANGE),0);
        if(TabCtrl_GetCurSel(app.metadataTabs)!=3||!(GetWindowLongPtrW(observationText,GWL_STYLE)&WS_VISIBLE))throw std::runtime_error("observation selection");
        if(!(GetWindowLongPtrW(observationWrapButton,GWL_STYLE)&WS_VISIBLE))throw std::runtime_error("wrap toggle visible in observation tab");
        RedrawWindow(app.side,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
        CaptureV0412Ui(AppDirectory()/L"observation-ui.png",app.side);
        app.darkTheme=true;ApplyTheme();
        colorAt(L"movie",RGB(255,255,255));colorAt(L"02:11:38",RGB(255,255,255));colorAt(L"Other",RGB(255,255,255));
        CaptureV0412Ui(AppDirectory()/L"observation-night.png",app.side);
        app.darkTheme=false;ApplyTheme();
        auto originalColors=app.observationColors;
        ShowFontDialog([&](HWND h){
            SetDlgItemTextW(h,2801,L"#GG0000");SendMessageW(h,WM_COMMAND,IDOK,0);
            if(!IsWindow(h)||Text(GetDlgItem(h,2899)).empty())throw std::runtime_error("invalid palette rejected");
            SendMessageW(h,WM_COMMAND,IDCANCEL,0);
        });
        if(app.observationColors!=originalColors)throw std::runtime_error("palette invalid/cancel changed settings");
        ShowFontDialog([&](HWND h){
            SetDlgItemTextW(h,2801,L"#112233");SetDlgItemTextW(h,2803,L"#ABCDEF");
            CaptureV0412Ui(AppDirectory()/L"observation-font-colors.png",h);
            SendMessageW(h,WM_COMMAND,IDOK,0);
        });
        RenderObservation(sample,true);
        colorAt(L"02:11:38",RGB(17,34,51));colorAt(L"https://",RGB(171,205,239));
        ViewerSettings paletteSettings;paletteSettings.observationColors=app.observationColors;
        if(ParseViewerSettings(SerializeViewerSettings(paletteSettings)).observationColors!=app.observationColors)throw std::runtime_error("palette persistence");
        app.observationColors=originalColors;RefreshObservationAppearance();SaveSettings();
        ShowCacheSettings(0,[&](HWND h){
            RECT client{},capacity{};
            GetClientRect(h,&client);GetWindowRect(GetDlgItem(h,2441),&capacity);
            MapWindowPoints(nullptr,h,reinterpret_cast<POINT*>(&capacity),2);
            if(!(GetWindowLongPtrW(GetDlgItem(h,2413),GWL_STYLE)&WS_VISIBLE)||capacity.top<0||capacity.bottom>client.bottom)throw std::runtime_error("observation capacity row visible");
            SendMessageW(h,WM_COMMAND,2413,0);
            if(SendDlgItemMessageW(h,2413,BM_GETCHECK,0,0)!=BST_CHECKED||!(GetWindowLongPtrW(GetDlgItem(h,2443),GWL_STYLE)&WS_VISIBLE))throw std::runtime_error("observation details selected");
            if(GetWindowLongPtrW(GetDlgItem(h,2430),GWL_STYLE)&WS_VISIBLE)throw std::runtime_error("memory details hidden for observation");
            RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
            if(Text(GetDlgItem(h,2423)).find(L" / ")==std::wstring::npos)throw std::runtime_error("current usage / configured capacity");
            CaptureV0412Ui(AppDirectory()/L"observation-cache-settings.png",h);
            if(Text(GetDlgItem(h,2441))!=L"10")throw std::runtime_error("initial capacity");
            RECT minimum{0,0,480+GetSystemMetrics(SM_CXVSCROLL),320};
            AdjustWindowRectEx(&minimum,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(h,GWL_EXSTYLE)));
            SetWindowPos(h,nullptr,0,0,minimum.right-minimum.left,minimum.bottom-minimum.top,SWP_NOMOVE|SWP_NOZORDER);
            SendMessageW(h,WM_VSCROLL,SB_BOTTOM,0);
            RECT footer{},minimumClient{};GetClientRect(h,&minimumClient);GetWindowRect(GetDlgItem(h,IDOK),&footer);MapWindowPoints(nullptr,h,reinterpret_cast<POINT*>(&footer),2);
            if(minimumClient.right<480||minimumClient.bottom<320||footer.top<0||footer.bottom>minimumClient.bottom)throw std::runtime_error("minimum dialog size and fixed footer");
            if(!(GetWindowLongPtrW(GetDlgItem(h,2443),GWL_STYLE)&WS_VISIBLE))throw std::runtime_error("observation details reachable at minimum size");
            RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
            CaptureV0412Ui(AppDirectory()/L"cache-settings-minimum.png",h);
            SetDlgItemTextW(h,2441,L"1");SendMessageW(h,WM_COMMAND,IDOK,0);
        });
        if(app.observationMB!=1)throw std::runtime_error("capacity apply");
        ViewerSettings settings;settings.observationMB=42;
        if(ParseViewerSettings(SerializeViewerSettings(settings)).observationMB!=42||!ParseViewerSettings("{\"version\":3}").memoryCache)throw std::runtime_error("settings roundtrip");
        app.layout=old;Layout();
        report<<"ALL PASSED\n";return 0;
    }catch(const winrt::hresult_error& e){report<<"FAIL HRESULT: "<<std::hex<<static_cast<unsigned>(e.code())<<std::endl;return 1;}
    catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';return 1;}
}
