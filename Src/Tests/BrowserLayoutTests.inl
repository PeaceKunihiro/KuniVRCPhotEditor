int BrowserLayoutTest(){
    auto directory=AppDirectory();fs::create_directories(directory);
    TestReport report(directory/L"v070-ui-result.txt");
    ShowWindow(app.window,SW_SHOWNOACTIVATE);
    int failures=0;
    auto check=[&](bool good,const char* message){report<<(good?"PASS: ":"FAIL: ")<<message<<std::endl;if(!good)++failures;};
    for(int pt:{10,18,24}){
        SetAppFont(L"",pt,false);
        for(int width:{760,1180}){
            SetWindowPos(app.window,nullptr,0,0,width,900,SWP_NOMOVE|SWP_NOZORDER);
            Layout();
            RECT client{};GetClientRect(app.window,&client);
            std::vector<RECT> boxes;
            for(int id:{HistoryBack,HistoryForward,PathEdit,OpenPath,Browse,SearchEdit,SearchMode,SearchButton,RecordToggle,RecordIndicator,Bookmarks,CategoryMenu,SortMenu,ViewMenu,Options,Help}){
                auto h=AppControl(id);if(!IsWindowVisible(h))continue;RECT r{};GetWindowRect(h,&r);MapWindowPoints(nullptr,app.window,reinterpret_cast<POINT*>(&r),2);
                check(r.left>=0&&r.right<=client.right&&r.top>=0&&r.bottom<=client.bottom,"toolbar control fits window");
                for(auto& other:boxes){RECT overlap{};check(!IntersectRect(&overlap,&r,&other),"toolbar controls do not overlap");}
                boxes.push_back(r);
            }
            check(!IsWindowVisible(app.history)&&!IsWindowVisible(AppControl(ResetView))&&!IsWindowVisible(app.placement),"legacy controls are hidden");
            check((GetWindowLongPtrW(app.path,GWL_STYLE)&ES_READONLY)==0,"address remains editable");
        }
    }
    SetAppFont(L"",10,false);
    auto addressMenu=BuildAddressMenu(app.path,{L"C:\\folder&name"});
    check(GetMenuState(addressMenu,WM_COPY,MF_BYCOMMAND)!=UINT(-1)&&GetMenuState(addressMenu,WM_PASTE,MF_BYCOMMAND)!=UINT(-1),"address retains clipboard commands");
    wchar_t historyLabel[256]{};GetMenuStringW(addressMenu,10000,historyLabel,256,MF_BYCOMMAND);
    check(std::wstring(historyLabel).find(L"&&")!=std::wstring::npos,"address history escapes menu ampersands");DestroyMenu(addressMenu);
    auto menu=BuildOptionsMenu();
    check(GetMenuState(menu,1,MF_BYCOMMAND)!=UINT(-1)&&GetMenuState(menu,12,MF_BYCOMMAND)==UINT(-1)&&GetMenuState(menu,17,MF_BYCOMMAND)==UINT(-1),"cache settings has one entry");
    check(GetMenuState(menu,8,MF_BYCOMMAND)!=UINT(-1)&&GetMenuState(menu,22,MF_BYCOMMAND)!=UINT(-1),"grouped settings retain recording and export");
    DestroyMenu(menu);
    auto path=directory/L"typed-address";fs::create_directories(path);
    SetWindowTextW(app.path,path.c_str());
    SendMessageW(app.path,WM_KEYDOWN,VK_RETURN,0);
    auto until=GetTickCount64()+10000;
    while(app.folderPending&&GetTickCount64()<until){MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}Sleep(10);}
    check(Same(app.folder,path.wstring())&&!app.folderPending,"typed address Enter loads folder");
    extern void CaptureV0412Ui(const fs::path&,HWND);
    CaptureV0412Ui(directory/L"v070-browser.png",app.window);
    report<<(failures?"FAILED":"ALL PASSED")<<std::endl;
    return failures?1:0;
}
