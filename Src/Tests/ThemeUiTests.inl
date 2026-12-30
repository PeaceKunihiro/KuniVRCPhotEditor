void RunV0421ThemeTests(std::ostream& report,const std::function<void(const wchar_t*)>& capture){
    auto require=[&](bool ok,const char* label){if(!ok)throw std::runtime_error(label);report<<"PASS: "<<label<<'\n';};
    auto savedQuery=contrastQuery;auto savedState=contrastState;bool savedDark=app.darkTheme;
    struct Restore{std::function<void()> work;~Restore(){work();}} restore{[&]{contrastQuery=savedQuery;contrastState=savedState;app.darkTheme=savedDark;if(app.window)ApplyTheme();}};
    int queries=0;bool success=false,high=false;
    contrastQuery=[&](bool& result){++queries;result=high;return success;};contrastState={};app.darkTheme=true;
    require(ThemeBackground()==GetSysColor(COLOR_WINDOW)&&queries==1,"v0.4.21 initial contrast query failure uses system colors");
    for(int i=0;i<1000;++i){ThemeBackground();ThemeForeground();ThemeBrush();}
    require(queries==1,"v0.4.21 failed initial query is not repeated by drawing");
    success=true;ApplyTheme();require(queries==2&&ThemeBackground()==RGB(32,32,32),"v0.4.21 successful refresh restores requested dark theme");
    high=true;ApplyTheme();require(queries==3&&ThemeBackground()==GetSysColor(COLOR_WINDOW)&&app.darkTheme,"v0.4.21 contrast mode uses system colors without overwriting dark preference");
    success=false;ApplyTheme();require(queries==4&&ThemeBackground()==GetSysColor(COLOR_WINDOW),"v0.4.21 refresh failure retains last known contrast state");
    success=true;high=false;
    if(app.window)SendMessageW(app.window,WM_SETTINGCHANGE,0,0);else ApplyTheme();
    require(queries==5&&ThemeBackground()==RGB(32,32,32),"v0.4.21 setting change refreshes cached contrast state");
    if(capture)capture(L"v0421-theme-dark.png");
    high=true;if(app.window)SendMessageW(app.window,WM_THEMECHANGED,0,0);else ApplyTheme();
    require(queries==6&&ThemeBackground()==GetSysColor(COLOR_WINDOW),"v0.4.21 theme change refreshes cached contrast state");
    if(app.window){require(ListView_GetBkColor(app.list)==GetSysColor(COLOR_WINDOW)&&ListView_GetTextColor(app.list)==GetSysColor(COLOR_WINDOWTEXT),"v0.4.21 simulated contrast updates list colors");if(capture)capture(L"v0421-theme-contrast-simulated.png");}
    high=false;int colorNotifications=0;
    if(app.window){SetWindowSubclass(app.list,ContrastColorProbe,421,reinterpret_cast<DWORD_PTR>(&colorNotifications));SendMessageW(app.window,WM_SYSCOLORCHANGE,0,0);RemoveWindowSubclass(app.list,ContrastColorProbe,421);}else ApplyTheme();
    require(queries==7&&ThemeBackground()==RGB(32,32,32),"v0.4.21 system color change restores cached normal mode");
    if(app.window)require(colorNotifications>0,"v0.4.21 system color change is forwarded to child controls");
    success=false;ApplyTheme();require(queries==8&&ThemeBackground()==RGB(32,32,32),"v0.4.21 refresh failure retains last known normal state");
    success=true;int before=queries;HDC dc=CreateCompatibleDC(nullptr);
    for(int i=0;i<1000;++i){ThemeControlColor(dc);ThemeBackground();ThemeForeground();ThemeBrush();}
    if(app.window)RedrawWindow(app.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    bool darkColors=GetTextColor(dc)==RGB(235,235,235)&&GetBkColor(dc)==RGB(32,32,32);DeleteDC(dc);
    require(queries==before&&darkColors,"v0.4.21 control colors and repaint reuse state without OS queries");
    report<<"INFO: v0.4.21 contrast control-color calls=1000 additional_queries="<<queries-before<<'\n';
    app.darkTheme=false;ApplyTheme();require(ThemeBackground()==RGB(232,238,245)&&ThemeForeground()==RGB(23,42,67),"normal theme uses the blue-gray surface and navy labels");
    if(capture)capture(L"v0421-theme-light.png");
}
