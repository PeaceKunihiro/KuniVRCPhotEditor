void RunLicenseUiTests(const fs::path& folder,std::ostream& report,const std::function<void(HWND,const wchar_t*)>& capture){
    auto require=[&](bool ok,const char* text){if(!ok)throw std::runtime_error(text);report<<"PASS: "<<text<<'\n';};
    auto source=TestRepository();
    const fs::path paths[]{source/L"LICENSE.txt",source/L"Documents/THIRD_PARTY_NOTICES.md",source/L"third_party/libwebp-1.6.0/COPYING",source/L"third_party/libwebp-1.6.0/PATENTS"};
    for(size_t i=0;i<Resources.size();++i){std::ifstream in(paths[i],std::ios::binary);require(bool(in),"v0.5.2 license source exists");std::string bytes((std::istreambuf_iterator<char>(in)),{});require(ResourceBytes(Resources[i])==bytes,"v0.5.2 embedded license matches original bytes");}
    auto texts=LicenseTexts();require(texts[0].find(L"Copyright (c) 2026 PeaceKunihiro")!=std::wstring::npos&&texts[1].find(L"Neither the name of Google")!=std::wstring::npos&&texts[2].find(L"Additional IP Rights Grant")!=std::wstring::npos,"v0.5.2 license notices mapped to correct tabs");
    bool dark=app.darkTheme;
    struct Restore{bool dark;~Restore(){app.darkTheme=dark;}} restore{dark};
    for(bool night:{false,true}){app.darkTheme=night;ShowLicenseInfo([&](HWND h){
        auto tabs=GetDlgItem(h,Tabs),body=GetDlgItem(h,Body);require(TabCtrl_GetItemCount(tabs)==3&&(GetWindowLongPtrW(body,GWL_STYLE)&ES_READONLY),"v0.5.2 three tabs and read-only body");
        for(int i=0;i<3;++i){TabCtrl_SetCurSel(tabs,i);NMHDR notification{tabs,Tabs,TCN_SELCHANGE};SendMessageW(h,WM_NOTIFY,Tabs,reinterpret_cast<LPARAM>(&notification));require(Text(body)==texts[i],"v0.5.2 complete license text shown on tab change");SendMessageW(body,EM_SETSEL,0,-1);DWORD first=0,last=0;SendMessageW(body,EM_GETSEL,reinterpret_cast<WPARAM>(&first),reinterpret_cast<LPARAM>(&last));require(last==texts[i].size(),"v0.5.2 full license can be selected for copying");}
        capture(h,night?L"v052-license-night.png":L"v052-license-light.png");
        for(auto size:std::array<SIZE,2>{{{600,340},{900,620}}}){SetWindowPos(h,nullptr,0,0,size.cx,size.cy,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);RECT content{},button{};GetWindowRect(body,&content);GetWindowRect(GetDlgItem(h,IDCANCEL),&button);require(content.bottom<button.top&&content.right>content.left&&content.bottom>content.top,"v0.5.2 resizing keeps license text above close button");}
        TabCtrl_SetCurSel(tabs,0);NMHDR notification{tabs,Tabs,TCN_SELCHANGE};SendMessageW(h,WM_NOTIFY,Tabs,reinterpret_cast<LPARAM>(&notification));require(SendMessageW(body,EM_GETFIRSTVISIBLELINE,0,0)==0,"v0.5.2 tab change resets scroll position");
    });}
}
