// Operation panels reuse existing commands and controls. The File category also
// restores normal directory browsing when leaving a MyList.
void CaptureV0412Ui(const fs::path&,HWND);
namespace {
constexpr int ShellTab=7000,ShellToggle=7010,ShellManage=7020;
constexpr int RefreshLabel=7041,RefreshMinutes=7042,RefreshUnit=7043,RefreshEnabled=7044;
struct ShellRow {int category,id,group;HWND h;};
std::vector<ShellRow> shellRows;
struct ShellHeading{int category,id;HWND h;};std::vector<ShellHeading> shellHeadings;
std::array<HWND,5> shellTabs{};
std::array<int,5> shellScroll{};
RECT shellContent{},shellPanel{};
int shellExtent=0,shellViewport=1;
bool shellLaying=false,editBlink=false,editBlinkRunning=false;
constexpr UINT_PTR EditBlinkTimer=19;
bool ShellDrawEditing(DRAWITEMSTRUCT* draw){
 if(draw->CtlID!=ShellManage)return false;auto r=draw->rcItem;int saved=SaveDC(draw->hDC);
 bool red=editBlinkRunning&&editBlink;SetDCBrushColor(draw->hDC,red?RGB(255,0,0):ThemeBackground());FillRect(draw->hDC,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
 FrameRect(draw->hDC,&r,GetSysColorBrush(COLOR_GRAYTEXT));SetBkMode(draw->hDC,TRANSPARENT);SelectObject(draw->hDC,UiFont());SetTextColor(draw->hDC,red?RGB(255,255,255):ThemeForeground());
 auto text=Text(draw->hwndItem);DrawTextW(draw->hDC,text.c_str(),-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
 if(draw->itemState&ODS_FOCUS){InflateRect(&r,-3,-3);DrawFocusRect(draw->hDC,&r);}RestoreDC(draw->hDC,saved);return true;
}
const wchar_t* shellNames[]{L"ファイル",L"表示",L"マイリスト",L"設定",L"画像情報"};
std::function<void(HMENU,HWND)> bookmarkMenuProbe;
bool ShellBookmarkReady(){return !app.folder.empty()&&!app.folderPending&&!app.mylistView&&!GuiShellManaging()&&!app.closing;}
bool ShellBookmarkRegistered(){return !app.folder.empty()&&!app.mylistView&&!GuiShellManaging()&&std::any_of(app.bookmarks.begin(),app.bookmarks.end(),[](auto& path){return SameFolderAddress(path,app.folder);});}
void ShellToggleBookmark(){
    if(!ShellBookmarkReady())return;
    auto found=std::find_if(app.bookmarks.begin(),app.bookmarks.end(),[](auto& path){return SameFolderAddress(path,app.folder);});
    if(found!=app.bookmarks.end())RemoveBookmark(size_t(found-app.bookmarks.begin()));
    else AddBookmark(app.folder);
}
bool ShellDrawBookmark(DRAWITEMSTRUCT* draw){
    if(draw->CtlID!=7037)return false;
    bool registered=ShellBookmarkRegistered(),ready=ShellBookmarkReady();auto r=draw->rcItem;int saved=SaveDC(draw->hDC);
    if(registered){auto brush=CreateSolidBrush(RGB(255,152,0));FillRect(draw->hDC,&r,brush);DeleteObject(brush);}else PaintBackdrop(draw->hwndItem,draw->hDC,r);
    FrameRect(draw->hDC,&r,GetSysColorBrush(COLOR_GRAYTEXT));SetBkMode(draw->hDC,TRANSPARENT);SelectObject(draw->hDC,UiFont());
    SetTextColor(draw->hDC,!ready?ThemeIconColor(false,true):registered?RGB(0,0,0):ThemeIconColor(false,false));DrawTextW(draw->hDC,L"☆",1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    if(draw->itemState&(ODS_FOCUS|ODS_SELECTED)){InflateRect(&r,-3,-3);DrawFocusRect(draw->hDC,&r);}RestoreDC(draw->hDC,saved);return true;
}
HWND ShellAdd(int cat,int id,const wchar_t* text,int group=-1,DWORD style=BS_PUSHBUTTON){
    auto h=CreateWindowExW(0,L"BUTTON",text,WS_CHILD|WS_TABSTOP|style,0,0,1,1,app.shellPane,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
    SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),FALSE);shellRows.push_back({cat,id,group,h});return h;
}
void ShellMove(HWND h,int x,int y,int w,int height,bool show=true){
    if(!h)return;SetWindowPos(h,nullptr,x,y,std::max(1,w),std::max(1,height),SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS);ShowWindow(h,show?SW_SHOW:SW_HIDE);
}
void ShellBookmark(int action){
    // Use the same safety checks and canonical-address comparison as the menu.
    if(action==0)AddBookmark(Text(app.path));
    else if(action==1){auto at=std::find_if(app.bookmarks.begin(),app.bookmarks.end(),[](auto& p){return SameFolderAddress(p,app.folder);});if(at!=app.bookmarks.end())RemoveBookmark(size_t(at-app.bookmarks.begin()));}
    else if(action==2)SetBookmarkCache(!app.bookmarkCache,true);
    else StartManualCache();
}
void ShellPopup(HMENU menu,HWND anchor,const std::function<void(UINT)>& run){RECT r{};GetWindowRect(anchor,&r);auto id=TrackUiMenu(menu,TPM_RETURNCMD,r.left,r.bottom,app.window,nullptr);DestroyMenu(menu);if(id)run(id);}
void ShellBookmarkMenu(HWND anchor){auto menu=BuildBookmarkMenu();if(bookmarkMenuProbe){bookmarkMenuProbe(menu,anchor);DestroyMenu(menu);}else ShellPopup(menu,anchor,RunBookmarkMenuAction);}
LRESULT CALLBACK BookmarkIconProc(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR){
    if(m==WM_CONTEXTMENU||m==WM_RBUTTONUP){ShellBookmarkMenu(h);return 0;}
    if(m==WM_NCDESTROY)RemoveWindowSubclass(h,BookmarkIconProc,id);
    return DefSubclassProc(h,m,w,l);
}
void CommitFolderRefreshInput(HWND edit){
    if(app.closing)return;
    const auto text=Text(edit);
    int minutes=0;
    bool valid=!text.empty()&&text.size()<=4;
    for(wchar_t c:text){
        if(c<L'0'||c>L'9'||!valid){valid=false;break;}
        minutes=10*minutes+(c-L'0');
    }
    if(valid&&minutes>=1&&minutes<=ViewerSettings::MaxFolderRefreshMinutes&&minutes!=app.folderRefreshMinutes){
        int previous=app.folderRefreshMinutes;
        app.folderRefreshMinutes=minutes;
        if(SaveSettings(false))FolderRefreshSettingsChanged();
        else{app.folderRefreshMinutes=previous;Counts(L"自動更新間隔を保存できませんでした。");}
    }
    auto value=std::to_wstring(app.folderRefreshMinutes);
    if(text!=value)SetWindowTextW(edit,value.c_str());
}
LRESULT CALLBACK FolderRefreshEditProc(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR){
    if(m==WM_GETDLGCODE){
        auto flags=DefSubclassProc(h,m,w,l);
        auto key=reinterpret_cast<const MSG*>(l);
        return key&&key->wParam==VK_RETURN?flags|DLGC_WANTMESSAGE:flags;
    }
    if(m==WM_KEYDOWN&&w==VK_RETURN){CommitFolderRefreshInput(h);return 0;}
    if(m==WM_CHAR&&w==VK_RETURN)return 0;
    if(m==WM_NCDESTROY)RemoveWindowSubclass(h,FolderRefreshEditProc,id);
    return DefSubclassProc(h,m,w,l);
}
LRESULT CALLBACK ShellPaneProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==WM_DRAWITEM&&(ShellDrawBookmark(reinterpret_cast<DRAWITEMSTRUCT*>(l))||ShellDrawEditing(reinterpret_cast<DRAWITEMSTRUCT*>(l))))return TRUE;
    if(m==WM_TIMER&&w==EditBlinkTimer){editBlink=!editBlink;InvalidateRect(GetDlgItem(h,ShellManage),nullptr,FALSE);return 0;}
    if(m==WM_VSCROLL){SCROLLINFO si{sizeof(si),SIF_ALL};GetScrollInfo(h,SB_VERT,&si);auto& pos=shellScroll[app.shellCategory];switch(LOWORD(w)){case SB_THUMBTRACK:pos=si.nTrackPos;break;case SB_LINEUP:pos-=UiControlHeight();break;case SB_LINEDOWN:pos+=UiControlHeight();break;case SB_PAGEUP:pos-=si.nPage;break;case SB_PAGEDOWN:pos+=si.nPage;break;case SB_TOP:pos=0;break;case SB_BOTTOM:pos=si.nMax;break;}Layout();return 0;}
    if(m==WM_MOUSEWHEEL){GuiShellWheel(GET_WHEEL_DELTA_WPARAM(w));return 0;}
    if(m==WM_COMMAND||m==WM_NOTIFY||m==WM_DRAWITEM||m==WM_MEASUREITEM)return SendMessageW(app.window,m,w,l);
    if(m==WM_CTLCOLORSTATIC||m==WM_CTLCOLOREDIT||m==WM_CTLCOLORLISTBOX||m==WM_CTLCOLORBTN)return ThemeControlColor(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));
    if(m==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);PaintBackdrop(h,reinterpret_cast<HDC>(w),r);return 1;}
    return DefWindowProcW(h,m,w,l);
}
}
RECT GuiShellContent(){return shellContent;}
RECT GuiShellPanel(){return shellPanel;}
int GuiShellScroll(){return shellScroll[app.shellCategory];}
bool GuiShellManaging(){return app.shellCategory==2&&mylist::Editing();}
void GuiShellWheel(int delta){shellScroll[app.shellCategory]-=delta/WHEEL_DELTA*(UiControlHeight()+8)*2;Layout();}
void GuiShellSelect(int category){
    if(category==0&&(app.mylistView||mylist::Active())&&!mylist::LeaveForFiles())return;
    const bool wasManaging=GuiShellManaging();
    app.shellCategory=std::clamp(category,0,4);app.shellCollapsed=false;
    if(app.layout==L"none")app.layout=app.shellEdge;
    Layout();
    if(wasManaging!=GuiShellManaging())Counts();
    if(SidePreviewEnabled()&&!app.previewDedicated&&app.selected>=0&&!IsFolderItem(app.selected)&&app.selected<int(app.files.size())){
        // Reuse the bounded preview-only job; do not reselect the image, which
        // would discard an in-progress metadata edit.
        try{app.previewSourceKey=ThumbnailCache::Key(app.files[app.selected]);Job job{5,app.generation,app.selection,app.selected,app.files[app.selected]};job.width=1024;job.sourceKey=app.previewSourceKey;Queue(std::move(job),true);}catch(...){}
    }
    SaveSettings();
}
void GuiShellCreate(){
    WNDCLASSW wc{};wc.lpfnWndProc=ShellPaneProc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"KuniOperationPane";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);
    app.shellPane=CreateWindowExW(WS_EX_CONTROLPARENT,wc.lpszClassName,L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,0,0,1,1,app.window,nullptr,wc.hInstance,nullptr);
    for(int i=0;i<5;++i){auto text=std::wstring(i==0?L"▱ ":i==1?L"▦ ":i==2?L"☆ ":i==3?L"⚙ ":L"▤ ")+shellNames[i];shellTabs[i]=CreateWindowExW(0,L"BUTTON",text.c_str(),WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,0,0,1,1,app.window,reinterpret_cast<HMENU>(INT_PTR(ShellTab+i)),wc.hInstance,nullptr);SendMessageW(shellTabs[i],WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),FALSE);}
    app.shellToggle=CreateWindowExW(0,L"BUTTON",L"＞",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,1,1,app.window,reinterpret_cast<HMENU>(INT_PTR(ShellToggle)),wc.hInstance,nullptr);SendMessageW(app.shellToggle,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),FALSE);
    auto tips=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_ALWAYSTIP,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,app.window,nullptr,wc.hInstance,nullptr);
    for(int i=0;i<6;++i){TOOLINFOW tool{sizeof(tool)};tool.uFlags=TTF_IDISHWND|TTF_SUBCLASS;tool.hwnd=app.window;tool.uId=reinterpret_cast<UINT_PTR>(i<5?shellTabs[i]:app.shellToggle);tool.lpszText=const_cast<wchar_t*>(i<5?shellNames[i]:L"操作パネルを収納／復帰（F8）");SendMessageW(tips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));}
    for(int id:{HistoryBack,HistoryForward,OpenPath,Browse,PathEdit,RecordToggle,RecordIndicator,SearchEdit,SearchMode,SearchButton,Placement})SetParent(AppControl(id),app.shellPane);
    SetParent(app.side,app.shellPane);
    auto refreshControl=[&](const wchar_t* type,const wchar_t* text,int id,DWORD style){
        return CreateWindowExW(0,type,text,WS_CHILD|style,0,0,1,1,app.shellPane,reinterpret_cast<HMENU>(INT_PTR(id)),wc.hInstance,nullptr);
    };
    refreshControl(L"STATIC",L"自動更新間隔:",RefreshLabel,SS_CENTERIMAGE|SS_ENDELLIPSIS|SS_NOPREFIX);
    auto refreshEdit=refreshControl(L"EDIT",std::to_wstring(app.folderRefreshMinutes).c_str(),RefreshMinutes,WS_TABSTOP|WS_BORDER|ES_NUMBER|ES_AUTOHSCROLL);
    SetWindowSubclass(refreshEdit,FolderRefreshEditProc,RefreshMinutes,0);
    refreshControl(L"STATIC",L"分",RefreshUnit,SS_CENTERIMAGE|SS_NOPREFIX);
    refreshControl(L"BUTTON",app.folderRefreshEnabled?L"有効":L"無効",RefreshEnabled,WS_TABSTOP|BS_AUTOCHECKBOX);
    SendDlgItemMessageW(app.shellPane,RefreshEnabled,BM_SETCHECK,app.folderRefreshEnabled?BST_CHECKED:BST_UNCHECKED,0);
    ShellAdd(0,7037,L"☆");ShellAdd(0,7038,L"戻る");ShellAdd(0,7039,L"進む");ShellAdd(0,7040,L"再読み込み");ShellAdd(0,7030,L"フォルダー履歴");ShellAdd(0,7031,L"バックアップを開く");ShellAdd(0,7032,L"ブックマーク一覧");ShellAdd(0,7033,L"＋ ブックマークに追加");ShellAdd(0,7034,L"－ ブックマークを解除");ShellAdd(0,7035,L"ブックマーク優先",-1,BS_AUTOCHECKBOX);ShellAdd(0,7036,L"キャッシュする");
    auto star=GetDlgItem(app.shellPane,7037);SendMessageW(star,BM_SETSTYLE,BS_OWNERDRAW,TRUE);SetWindowSubclass(star,BookmarkIconProc,737,0);
    TOOLINFOW starTip{sizeof(starTip)};starTip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;starTip.hwnd=app.window;starTip.uId=reinterpret_cast<UINT_PTR>(star);starTip.lpszText=const_cast<wchar_t*>(L"左クリック：表示フォルダーの登録／解除　右クリック：ブックマーク一覧");SendMessageW(tips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&starTip));
    ShellAdd(1,7100,L"表示切替：A/B");ShellAdd(1,7101,L"サムネイルサイズ自動化",-1,BS_AUTOCHECKBOX);ShellAdd(1,7102,L"AB_を含む画像を表示",-1,BS_AUTOCHECKBOX);ShellAdd(1,7103,L"並べ替え ▼");
    const wchar_t* modes[]{L"分類なし",L"タグ別",L"人物別",L"ワールド別",L"グループ別",L"撮影者別"};for(int i=0;i<6;++i)ShellAdd(1,7110+i,modes[i],-1,BS_RADIOBUTTON|BS_PUSHLIKE);ShellAdd(1,7120,L"閲覧状態をリセット");
    ShellAdd(2,ShellManage,L"編集モード：OFF",-1,BS_OWNERDRAW);ShellAdd(2,7021,L"マイリスト一覧 ▼");ShellAdd(2,7022,L"新しいリストを作成…");ShellAdd(2,7023,L"画像 ▼");ShellAdd(2,7024,L"再生 ▼");ShellAdd(2,7025,L"ZIP ▼");ShellAdd(2,7026,L"容量設定");
    for(auto group:std::vector<std::tuple<int,int,const wchar_t*>>{{0,7700,L"移動"},{0,7701,L"ブックマーク"},{0,7702,L"履歴・バックアップ"},{0,7703,L"検索"},{0,7704,L"配置・更新"},{1,7710,L"表示方法"},{1,7711,L"並べ替え"},{1,7712,L"分類"}}){auto c=CreateWindowExW(0,L"STATIC",std::get<2>(group),WS_CHILD|SS_NOPREFIX,0,0,1,1,app.shellPane,reinterpret_cast<HMENU>(INT_PTR(std::get<1>(group))),wc.hInstance,nullptr);SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(UiBoldFont()),FALSE);shellHeadings.push_back({std::get<0>(group),std::get<1>(group),c});}
    const wchar_t* groups[]{L"外観設定",L"記録・OCR",L"保存・バックアップ",L"キャッシュ",L"パフォーマンス",L"ヘルプ・バージョン情報"};
    for(int i=0;i<6;++i)ShellAdd(3,7600+i,groups[i]);
    for(auto e:std::vector<std::tuple<int,int,const wchar_t*>>{{0,19,L"背景画像…"},{0,20,L"背景画像を解除"},{0,18,L"フォント…"},{0,6,L"ナイトモード"},{0,15,L"ページを開くボタン"},{1,8,L"記録設定…"},{1,13,L"常駐モード"},{1,14,L"常駐OCR（次回記録開始から）"},{2,25,L"画像アプリ起動設定…"},{2,22,L"エクスポート設定…"},{2,2,L"フォルダー履歴保存"},{2,3,L"自動バックアップ"},{2,4,L"バックアップ作成数上限…"},{2,5,L"バックアップ削除…"},{2,21,L"旧バックアップを移行…"},{3,1,L"キャッシュ設定…"},{4,24,L"パフォーマンス…"},{5,101,L"更新確認…"},{5,102,L"簡単な使い方…"},{5,103,L"ライセンス情報…"}}){int action=std::get<1>(e);bool toggle=action==2||action==3||action==6||action==13||action==14||action==15;ShellAdd(3,7400+action,std::get<2>(e),std::get<0>(e),toggle?BS_AUTOCHECKBOX:BS_PUSHBUTTON);}
    auto categoryBar=GetDlgItem(app.window,3050);if(categoryBar)SetParent(categoryBar,app.shellPane);
    if(app.layout!=L"none")app.shellEdge=app.layout;
}
bool GuiShellCommand(WPARAM w,LPARAM){
    int id=LOWORD(w);if(id<ShellTab||id>7605)return false;
    if(id==RefreshMinutes){
        if(HIWORD(w)==EN_KILLFOCUS)CommitFolderRefreshInput(GetDlgItem(app.shellPane,id));
        return true;
    }
    if(id==RefreshEnabled){
        if(HIWORD(w)!=BN_CLICKED)return true;
        bool enabled=SendDlgItemMessageW(app.shellPane,id,BM_GETCHECK,0,0)==BST_CHECKED;
        if(enabled!=app.folderRefreshEnabled){
            bool previous=app.folderRefreshEnabled;
            app.folderRefreshEnabled=enabled;
            if(SaveSettings(false))FolderRefreshSettingsChanged();
            else{app.folderRefreshEnabled=previous;Counts(L"自動更新の設定を保存できませんでした。");}
        }
        SendDlgItemMessageW(app.shellPane,id,BM_SETCHECK,app.folderRefreshEnabled?BST_CHECKED:BST_UNCHECKED,0);
        SetDlgItemTextW(app.shellPane,id,app.folderRefreshEnabled?L"有効":L"無効");
        return true;
    }
    if(id>=ShellTab&&id<ShellTab+5){int cat=id-ShellTab;if(cat==app.shellCategory&&!app.shellCollapsed&&app.layout!=L"none"){app.shellCollapsed=true;SetFocus(app.shellToggle);Layout();SaveSettings();}else GuiShellSelect(cat);return true;}
    if(id==ShellToggle){if(app.layout==L"none"){app.layout=app.shellEdge;app.shellCollapsed=false;}else app.shellCollapsed=!app.shellCollapsed;SetFocus(app.shellToggle);Layout();SaveSettings();return true;}
    if(id==ShellManage){mylist::ToggleEditing();Layout();return true;}
    if(id>=7023&&id<=7026){mylist::CategoryAction(id-7023);return true;}
    if(id==7021){auto menu=CreatePopupMenu();try{auto lists=mylist::RegistrationLists();for(size_t i=0;i<lists.size();++i){auto name=lists[i].name;size_t at=0;while((at=name.find(L'&',at))!=name.npos){name.insert(at,L"&");at+=2;}AppendMenuW(menu,MF_STRING,1000+i,name.c_str());}if(lists.empty())AppendMenuW(menu,MF_STRING|MF_GRAYED,0,L"登録なし");ShellPopup(menu,GetDlgItem(app.shellPane,id),[&](UINT n){if(n>=1000&&n-1000<lists.size()){if(GuiShellManaging()){MessageBoxW(app.window,L"編集モードをOFFにしてから選択してください。",L"マイリスト",MB_OK);return;}mylist::ViewList(lists[n-1000].id);}});}catch(...){DestroyMenu(menu);}return true;}
    if(id==7022){mylist::Show(app.window,SelectedFiles(),{},true);return true;}
    if(id==7030){auto menu=CreatePopupMenu();for(size_t i=0;i<app.recent.size();++i)AppendMenuW(menu,MF_STRING,1000+i,app.recent[i].c_str());ShellPopup(menu,GetDlgItem(app.shellPane,id),[](UINT n){if(n>=1000&&n-1000<app.recent.size())LoadAddress(app.recent[n-1000]);});return true;}
    if(id==7031){auto folder=BackupStorageFolder(AppDataFile(AppDirectory(),L"backups.json"));if(!fs::is_directory(folder))MessageBoxW(app.window,L"バックアップフォルダーはまだ作成されていません。",L"バックアップ",MB_OK);else ShellExecuteW(app.window,L"open",folder.c_str(),nullptr,nullptr,SW_SHOWNORMAL);return true;}
    if(id==7032){BookmarkMenu();return true;}
    if(id==7037){ShellToggleBookmark();Layout();return true;}
    if(id>=7038&&id<=7040){SendMessageW(app.window,WM_COMMAND,id==7038?HistoryBack:id==7039?HistoryForward:OpenPath,0);return true;}
    if(id>=7033&&id<=7036){ShellBookmark(id-7033);Layout();return true;}
    if(id>=7100&&id<=7102){RunViewAction(id==7100?16:id==7101?9:100);return true;}
    if(id==7103){SendMessageW(app.window,WM_COMMAND,SortMenu,0);return true;}
    if(id>=7110&&id<=7115){const int modes[]{0,1,2,4,5,6};if(id==7110)RequestSort(app.sortMode);else if(app.mdbEnabled)RequestCategory(modes[id-7110]);Layout();return true;}
    if(id==7120){ResetViewer();return true;}
    if(id>=7600&&id<7606){app.settingsSections^=1<<(id-7600);Layout();SaveSettings();return true;}
    if(id>=7400&&id<7510){int action=id-7400;if(action==101)ShowUpdateChecker(app.window);else if(action==102)ShowQuickHelp();else if(action==103)ShowLicenseInfo();else RunOptionAction(action);Layout();return true;}
    return false;
}
void GuiShellLayout(){
    if(!app.shellPane||!app.list||!app.status||shellLaying)return;
    shellLaying=true;RefreshUiCaption();UiRepaintBatch repaint(app.window);
    RECT client{};GetClientRect(app.window,&client);int width=client.right,height=client.bottom,status=std::max(24,UiLineHeight()+4),bh=UiControlHeight(),gap=6;
    bool collapsed=app.shellCollapsed||app.layout==L"none";auto edge=app.layout==L"none"?app.shellEdge:app.layout;
    if(app.layout!=L"none")app.shellEdge=app.layout;
    int rail=64,tabH=std::max(24,std::min(std::max(76,bh*2),(height-status-16)/5)),toggle=32;
    int caption=UiCaptionHeight();shellContent={8,caption+8,width-8,height-status-8};RECT area=shellContent;
    if(!collapsed){if(edge==L"bottom"){int size=std::clamp(app.sideHeight,160,std::max(160,height-status-180));area.top=area.bottom-size;shellContent.bottom=area.top-8;area.top+=rail;}
        else{int size=std::clamp(app.sideWidth,280,std::max(280,width-360));if(edge==L"left"){area.right=area.left+size;shellContent.left=area.right+8;area.right-=rail;}else{area.left=area.right-size;shellContent.right=area.left-8;area.right-=rail;}}}
    shellPanel=area;
    ShellMove(app.shellPane,area.left,area.top,area.right-area.left,area.bottom-area.top,!collapsed);
    int railStart=edge==L"bottom"?shellContent.bottom+8:caption+8;
    for(int i=0;i<5;++i){auto h=shellTabs[i];SendMessageW(h,BM_SETCHECK,i==app.shellCategory?BST_CHECKED:BST_UNCHECKED,0);if(edge==L"bottom")ShellMove(h,8+i*(width-16)/5,railStart,(width-16)/5,rail,!collapsed);else ShellMove(h,area.right,caption+8+i*tabH,rail,tabH,!collapsed);}
    int tx=edge==L"left"?0:width-toggle,ty=(height-status-toggle)/2;
    if(edge==L"bottom"){tx=(width-toggle)/2;ty=height-status-toggle;}
    app.splitter=collapsed?RECT{}:edge==L"bottom"?RECT{8,shellContent.bottom,width-8,shellContent.bottom+8}:edge==L"left"?RECT{shellContent.left-8,caption+8,shellContent.left,height-status-8}:RECT{shellContent.right,caption+8,shellContent.right+8,height-status-8};
    // Expanded: follow the shared boundary. Collapsed: keep the recovery control at the window edge.
    if(!collapsed){tx=(app.splitter.left+app.splitter.right-toggle)/2;ty=(app.splitter.top+app.splitter.bottom-toggle)/2;}
    SetWindowTextW(app.shellToggle,edge==L"bottom"?L"∨":edge==L"left"?L"＜":L"＞");ShellMove(app.shellToggle,tx,ty,toggle,toggle);
    for(int id:{Bookmarks,Options,Help,ViewMenu,CategoryMenu,SortMenu,MyListsMenu,ResetView})ShowWindow(AppControl(id),SW_HIDE);
    for(auto& row:shellRows)ShowWindow(row.h,SW_HIDE);for(auto& heading:shellHeadings)ShowWindow(heading.h,SW_HIDE);
    if(app.shellCategory!=0)for(int id:{RefreshLabel,RefreshMinutes,RefreshUnit,RefreshEnabled})ShowWindow(GetDlgItem(app.shellPane,id),SW_HIDE);
    for(int id:{HistoryBack,HistoryForward,OpenPath,Browse,PathEdit,RecordToggle,RecordIndicator,SearchEdit,SearchMode,SearchButton,Placement})ShowWindow(AppControl(id),SW_HIDE);
    ShowWindow(app.history,SW_HIDE);
    auto star=GetDlgItem(app.shellPane,7037);auto starName=!ShellBookmarkReady()?L"ブックマーク（左操作不可・右クリックで一覧）":ShellBookmarkRegistered()?L"ブックマークを解除（右クリックで一覧）":L"ブックマークに追加（右クリックで一覧）";
    if(Text(star)!=starName)SetWindowTextW(star,starName);InvalidateRect(star,nullptr,FALSE);
    int cat=app.shellCategory;RECT pane{};GetClientRect(app.shellPane,&pane);
    // Reserve the scroll gutter even when its visibility changes this frame.
    int pw=std::max(40L,area.right-area.left-GetSystemMetrics(SM_CXVSCROLL)-16),ph=std::max(1L,pane.bottom);
    shellViewport=ph;int& scroll=shellScroll[cat];int y=8;
    // Compute extent before placing controls, so scrolling cannot strand a row.
    int desired=cat==0?27*(bh+gap)+40:cat==1?15*(bh+gap)+200:cat==2?(mylist::Active()?(GuiShellManaging()?14*(bh+gap)+340:9*(bh+gap)+150):7*(bh+gap)):0;
    if(cat==3){for(auto state:std::vector<std::pair<int,bool>>{{2,app.saveHistory},{3,app.autoBackup},{6,app.darkTheme},{13,app.residentMode},{14,app.residentOcr},{15,app.idLinks}})SendDlgItemMessageW(app.shellPane,7400+state.first,BM_SETCHECK,state.second?BST_CHECKED:BST_UNCHECKED,0);for(int g=0;g<6;++g){desired+=bh+gap;for(auto& row:shellRows)if(row.category==3&&row.group==g&&(app.settingsSections&(1<<g)))desired+=bh+gap;}}
    shellExtent=desired;scroll=std::clamp(scroll,0,std::max(0,desired-ph));
    auto place=[&](HWND h,int hgt=0){if(!hgt)hgt=bh;ShellMove(h,8,y-scroll,pw,hgt);y+=hgt+gap;};
    auto heading=[&](int id){auto h=GetDlgItem(app.shellPane,id);SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(UiBoldFont()),FALSE);y+=6;place(h,UiLineHeight()+8);};
    auto grid=[&](const std::vector<HWND>& controls,int maximum){int minimum=90;for(auto h:controls)minimum=std::max(minimum,UiTextWidth(Text(h))+24);int columns=std::clamp((pw+gap)/(minimum+gap),1,maximum),cell=(pw-gap*(columns-1))/columns;int rowY=y;for(size_t i=0;i<controls.size();++i)ShellMove(controls[i],8+int(i%columns)*(cell+gap),rowY+int(i/columns)*(bh+gap)-scroll,cell,bh);y+=int((controls.size()+columns-1)/columns)*(bh+gap);};
    if(cat==0){heading(7700);int button=(pw-3*gap)/4;int ids[]{HistoryBack,HistoryForward,7037,OpenPath};for(int i=0;i<4;++i)ShellMove(i==2?GetDlgItem(app.shellPane,7037):AppControl(ids[i]),8+i*(button+gap),y-scroll,button,bh);y+=bh+gap;
        place(app.path);place(AppControl(RecordToggle));place(AppControl(RecordIndicator));place(AppControl(Browse));
        heading(7701);grid({GetDlgItem(app.shellPane,7032),GetDlgItem(app.shellPane,7033),GetDlgItem(app.shellPane,7034),GetDlgItem(app.shellPane,7035),GetDlgItem(app.shellPane,7036)},2);
        heading(7702);grid({GetDlgItem(app.shellPane,7030),GetDlgItem(app.shellPane,7031),GetDlgItem(app.shellPane,7038),GetDlgItem(app.shellPane,7039),GetDlgItem(app.shellPane,7040)},2);
        SendDlgItemMessageW(app.shellPane,7035,BM_SETCHECK,app.bookmarkCache?BST_CHECKED:BST_UNCHECKED,0);
        heading(7703);SetWindowTextW(AppControl(SearchMode),app.metadataSearch?L"検索モード：メタデータ":L"検索モード：ファイル名");place(app.searchEdit);place(AppControl(SearchMode));place(app.searchButton);
        heading(7704);SendMessageW(app.placement,CB_SETCURSEL,app.layout==L"left"?1:app.layout==L"bottom"?2:app.layout==L"none"?3:0,0);ShellMove(app.placement,8,y-scroll,pw,bh+180);y+=bh+gap;
        const int refreshGap=4,unitWidth=std::max(14,UiLineHeight());
        const int inputWidth=std::min(pw/4,std::max(42,UiLineHeight()*3));
        const int checkWidth=std::min(pw/3,std::max(52,UiLineHeight()*2+GetSystemMetrics(SM_CXMENUCHECK)+8));
        const int labelWidth=std::max(1,pw-inputWidth-unitWidth-checkWidth-3*refreshGap);
        int x=8;
        for(auto control:{std::pair{RefreshLabel,labelWidth},std::pair{RefreshMinutes,inputWidth},std::pair{RefreshUnit,unitWidth},std::pair{RefreshEnabled,checkWidth}}){
            ShellMove(GetDlgItem(app.shellPane,control.first),x,y-scroll,control.second,bh);
            x+=control.second+refreshGap;
        }
        y+=bh+gap;
    }else if(cat==1){heading(7710);SetDlgItemTextW(app.shellPane,7100,app.hideFileNames?L"表示切替：B":L"表示切替：A");for(int id:{7100,7101,7102})place(GetDlgItem(app.shellPane,id));heading(7711);place(GetDlgItem(app.shellPane,7103));heading(7712);std::vector<HWND> choices;for(int id=7110;id<=7115;++id)choices.push_back(GetDlgItem(app.shellPane,id));grid(choices,3);y+=12;place(GetDlgItem(app.shellPane,7120));SendDlgItemMessageW(app.shellPane,7101,BM_SETCHECK,app.autoThumbnails?BST_CHECKED:BST_UNCHECKED,0);SendDlgItemMessageW(app.shellPane,7102,BM_SETCHECK,app.showBackupImages?BST_CHECKED:BST_UNCHECKED,0);const int modes[]{0,1,2,4,5,6};for(int i=0;i<6;++i){SendDlgItemMessageW(app.shellPane,7110+i,BM_SETCHECK,app.categoryMode==modes[i]?BST_CHECKED:BST_UNCHECKED,0);EnableWindow(GetDlgItem(app.shellPane,7110+i),!i||app.mdbEnabled);}
    }else if(cat==2){SetDlgItemTextW(app.shellPane,ShellManage,GuiShellManaging()?L"編集モード：ON":L"編集モード：OFF");for(auto& row:shellRows)if(row.category==cat&&row.id<7023)place(row.h);if(!mylist::Active())grid({GetDlgItem(app.shellPane,7023),GetDlgItem(app.shellPane,7024),GetDlgItem(app.shellPane,7025),GetDlgItem(app.shellPane,7026)},2);
    }else if(cat==3){for(int g=0;g<6;++g){auto header=GetDlgItem(app.shellPane,7600+g);auto label=Text(header);if(label.size()>2&&label[1]==L' ')label=label.substr(2);SetWindowTextW(header,((app.settingsSections&(1<<g)?L"▼ ":L"▶ ")+label).c_str());SendMessageW(header,WM_SETFONT,reinterpret_cast<WPARAM>(UiBoldFont()),FALSE);place(header);if(app.settingsSections&(1<<g)){std::vector<HWND> members;for(auto& row:shellRows)if(row.category==cat&&row.group==g)members.push_back(row.h);grid(members,2);}}}
    auto bar=GetDlgItem(app.shellPane,3050);if(bar){if(cat==1&&!collapsed){RECT region{8,y-scroll,pw+8,y-scroll+200};LayoutCategoryBar(region);y=region.top+scroll+8;}else ShowWindow(bar,SW_HIDE);}
    ShowWindow(app.side,!collapsed&&cat==4?SW_SHOW:SW_HIDE);if(!collapsed&&cat==4){ShellMove(app.side,0,0,pane.right,pane.bottom);LayoutSideView();}
    bool blink=GuiShellManaging()&&!collapsed;
    if(blink!=editBlinkRunning){editBlinkRunning=blink;editBlink=blink;if(blink)SetTimer(app.shellPane,EditBlinkTimer,1000,nullptr);else KillTimer(app.shellPane,EditBlinkTimer);InvalidateRect(GetDlgItem(app.shellPane,ShellManage),nullptr,FALSE);}
    desired=cat==2&&mylist::Active()?std::max(desired,y):y;SCROLLINFO si{sizeof(si),SIF_RANGE|SIF_PAGE|SIF_POS};si.nMax=std::max(0,desired-1);si.nPage=ph;si.nPos=scroll;SetScrollInfo(app.shellPane,SB_VERT,&si,TRUE);ShowScrollBar(app.shellPane,SB_VERT,cat!=4&&desired>ph);SCROLLINFO actual{sizeof(actual),SIF_POS};GetScrollInfo(app.shellPane,SB_VERT,&actual);if(actual.nPos!=scroll){scroll=actual.nPos;PostMessageW(app.window,WM_SIZE,IsZoomed(app.window)?SIZE_MAXIMIZED:SIZE_RESTORED,0);}
    MoveWindow(app.list,shellContent.left,shellContent.top,std::max(1L,shellContent.right-shellContent.left),std::max(1L,shellContent.bottom-shellContent.top),FALSE);
    ShellMove(app.status,8,height-status-4,width-16,status);
    if(app.autoThumbnails){int available=std::max(64L,shellContent.right-shellContent.left-GetSystemMetrics(SM_CXVSCROLL)-4);int tileGap=app.hideFileNames?2:8,span=256+tileGap,columns=std::max(1,(available+span-1)/span),desiredWidth=std::clamp(available/columns-tileGap,64,256);if(desiredWidth!=app.thumbnailWidth){app.thumbnailWidth=desiredWidth;SetTimer(app.window,ZoomTimer,150,nullptr);}}
    ArrangeImages();SyncBackdrop();mylist::LayoutEmbedded();mylist::UpdateWindowTitle();SetWindowPos(app.shellToggle,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);shellLaying=false;
}

// Finish painting outside the layout transaction; its guard intentionally consumes WM_PAINT.
void FlushSplitterPaint(){
 static bool painting=false;if(painting||UiRepaintActive()||!IsWindow(app.window))return;
 painting=true;bool ok=RedrawWindow(app.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_FRAME|RDW_UPDATENOW)!=FALSE;painting=false;
 if(!ok)InvalidateRect(app.window,nullptr,TRUE);
}
void MoveSplitterAt(LPARAM position){
 RECT r{};GetClientRect(app.window,&r);
 if(app.layout==L"bottom")app.sideHeight=std::clamp(int(r.bottom-std::max(24,UiLineHeight()+4)-12-GET_Y_LPARAM(position)),120,10000);
 else app.sideWidth=std::clamp(app.layout==L"left"?GET_X_LPARAM(position)-8:int(r.right-8-GET_X_LPARAM(position)),280,std::max(280,int(r.right)-176));
 Layout();FlushSplitterPaint();
}

bool GuiShellInput(const MSG& message){
    if(!app.shellPane||!IsWindowEnabled(app.window))return false;
    if(message.message==WM_KEYDOWN&&message.wParam==VK_F8){if(!(message.lParam&(1LL<<30)))GuiShellCommand(ShellToggle,0);return true;}
    if(message.message==WM_MOUSEWHEEL){
        POINT p{GET_X_LPARAM(message.lParam),GET_Y_LPARAM(message.lParam)};auto hovered=WindowFromPoint(p);
        if(!IsChild(app.window,hovered)&&hovered!=app.window)return false;
        if(hovered==app.side||IsChild(app.side,hovered))return false;
        wchar_t type[40]{};GetClassNameW(hovered,type,40);
        if(wcscmp(type,L"ComboLBox")==0||(wcscmp(type,L"ComboBox")==0&&SendMessageW(hovered,CB_GETDROPPEDSTATE,0,0)))return false;
        ScreenToClient(app.window,&p);
        if(!app.shellCollapsed&&app.layout!=L"none"&&PtInRect(&shellPanel,p)){GuiShellWheel(GET_WHEEL_DELTA_WPARAM(message.wParam));return true;}
    }
    if(message.message==WM_KEYDOWN&&message.wParam==VK_TAB){auto copy=message;return IsDialogMessageW(app.window,&copy)!=FALSE;}
    return false;
}

namespace {
struct SplitterProbe {unsigned moves=0,pending=0;};
LRESULT CALLBACK SplitterPaintProbe(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data){
 bool moving=m==WM_MOUSEMOVE&&app.draggingSplitter;auto result=DefSubclassProc(h,m,w,l);
 if(moving){auto& p=*reinterpret_cast<SplitterProbe*>(data);++p.moves;bool dirty=GetUpdateRect(h,nullptr,FALSE)!=0;EnumChildWindows(h,[](HWND child,LPARAM arg){if(IsWindowVisible(child)&&GetUpdateRect(child,nullptr,FALSE))*reinterpret_cast<bool*>(arg)=true;return TRUE;},reinterpret_cast<LPARAM>(&dirty));if(dirty)++p.pending;}
 return result;
}
void SaveSplitterScreen(const fs::path& path){
 RECT r{};GetWindowRect(app.window,&r);int w=r.right-r.left,h=r.bottom-r.top;auto screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};void* bits=nullptr;auto bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&bits,nullptr,0);if(!bitmap){DeleteDC(dc);ReleaseDC(nullptr,screen);throw std::runtime_error("screen capture unavailable");}auto old=SelectObject(dc,bitmap);bool ok=BitBlt(dc,0,0,w,h,screen,r.left,r.top,SRCCOPY)!=0;BITMAPFILEHEADER header{};header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(info.bmiHeader);header.bfSize=header.bfOffBits+w*h*4;std::ofstream out(path,std::ios::binary);out.write(reinterpret_cast<char*>(&header),sizeof(header));out.write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(info.bmiHeader));out.write(reinterpret_cast<char*>(bits),w*h*4);SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);ReleaseDC(nullptr,screen);if(!ok||!out)throw std::runtime_error("screen capture failed");
}
void RunSplitterRedrawTest(const fs::path& fixture,std::ostream& report){
 auto check=[&](bool good,const char* label){report<<(good?"PASS: ":"FAIL: ")<<label<<std::endl;if(!good)throw std::runtime_error(label);};
 auto root=AppDirectory()/(L"splitter-"+std::to_wstring(GetTickCount64()));auto photos=root/L"photos";fs::create_directories(photos);for(int i=0;i<414;++i)fs::copy_file(fixture,photos/(std::to_wstring(i)+L".png"));
 auto pump=[](unsigned ms){auto end=GetTickCount64()+ms;do{MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}Sleep(2);}while(GetTickCount64()<end);};
 OpenFolder(photos.wstring());auto end=GetTickCount64()+30000;while((app.folderPending||app.files.size()!=414)&&GetTickCount64()<end)pump(10);check(app.files.size()==414,"414 synthetic images opened");
 app.hideFileNames=true;app.autoThumbnails=false;ApplyThumbnailSize(true);SetWindowPos(app.window,HWND_TOP,30,30,1120,760,SWP_SHOWWINDOW);SetForegroundWindow(app.window);pump(200);bool realInput=GetForegroundWindow()==app.window;report<<(realInput?"INPUT: desktop":"INPUT: synthetic only; foreground desktop unavailable")<<std::endl;
 POINT cursor{};GetCursorPos(&cursor);struct Cleanup{POINT p;bool real;~Cleanup(){if(real){INPUT input{};input.type=INPUT_MOUSE;input.mi.dwFlags=MOUSEEVENTF_LEFTUP;SendInput(1,&input,sizeof(input));SetCursorPos(p.x,p.y);}RemoveWindowSubclass(app.window,SplitterPaintProbe,6457);}}cleanup{cursor,realInput};
 POINT inputPoint{};auto button=[&](DWORD flags){if(!realInput){POINT p=inputPoint;ScreenToClient(app.window,&p);SendMessageW(app.window,flags==MOUSEEVENTF_LEFTDOWN?WM_LBUTTONDOWN:WM_LBUTTONUP,flags==MOUSEEVENTF_LEFTDOWN?MK_LBUTTON:0,MAKELPARAM(p.x,p.y));pump(20);return;}INPUT input{};input.type=INPUT_MOUSE;input.mi.dwFlags=flags;check(SendInput(1,&input,sizeof(input))==1,"desktop mouse input delivered");pump(20);};SplitterProbe probe;SetWindowSubclass(app.window,SplitterPaintProbe,6457,reinterpret_cast<DWORD_PTR>(&probe));
 int scene=0;for(auto edge:{L"right",L"bottom",L"left"}){app.layout=edge;app.sideWidth=380;app.sideHeight=280;app.darkTheme=edge==std::wstring(L"right");GuiShellSelect(app.darkTheme?3:0);ApplyTheme();Layout();pump(100);POINT start{(app.splitter.left+app.splitter.right)/2,app.splitter.top+20};if(std::wstring(edge)==L"bottom")start={app.splitter.left+60,(app.splitter.top+app.splitter.bottom)/2};ClientToScreen(app.window,&start);inputPoint=start;if(realInput)SetCursorPos(start.x,start.y);pump(30);button(MOUSEEVENTF_LEFTDOWN);check(app.draggingSplitter,"input captures splitter");for(int i=0;i<12;++i){int delta=(i<6?i+1:11-i)*8;if(realInput)SetCursorPos(start.x+(std::wstring(edge)==L"bottom"?0:delta),start.y+(std::wstring(edge)==L"bottom"?delta:0));if(!realInput){POINT p{start.x+(std::wstring(edge)==L"bottom"?0:delta),start.y+(std::wstring(edge)==L"bottom"?delta:0)};ScreenToClient(app.window,&p);SendMessageW(app.window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x,p.y));}pump(30);if(realInput&&i==4)SaveSplitterScreen(root/(L"during-"+std::to_wstring(scene)+L".bmp"));}button(MOUSEEVENTF_LEFTUP);check(!app.draggingSplitter&&GetCapture()!=app.window,"release finalizes splitter");if(realInput)SaveSplitterScreen(root/(L"after-"+std::to_wstring(scene++)+L".bmp"));}
 app.layout=L"right";GuiShellSelect(0);Layout();pump(30);POINT p{app.splitter.left+3,app.splitter.top+20};ClientToScreen(app.window,&p);inputPoint=p;if(realInput)SetCursorPos(p.x,p.y);pump(10);button(MOUSEEVENTF_LEFTDOWN);ReleaseCapture();check(!app.draggingSplitter,"capture loss finalizes splitter");button(MOUSEEVENTF_LEFTUP);
 SetWindowPos(app.window,nullptr,0,0,1000,700,SWP_NOMOVE|SWP_NOZORDER);pump(50);check(!app.draggingSplitter&&GuiShellContent().right>GuiShellContent().left,"parent resize remains usable");report<<"MOVES "<<probe.moves<<" PENDING_AT_RETURN "<<probe.pending<<std::endl;check(probe.moves>0,"mouse movement handler processed");check(probe.pending==0,"drag handler returns after visible update regions are painted");report<<"ARTIFACTS "<<root.string()<<std::endl;
}
}

// Bounded smoke check for the changed UI only; no benchmarks or full regression.
int GuiShellTest(){
    bool thumbnailLimitOnly=std::wstring(GetCommandLineW()).find(L"--thumbnail-limit-test")!=std::wstring::npos;
    bool displayReuseOnly=std::wstring(GetCommandLineW()).find(L"--display-reuse-test")!=std::wstring::npos;
    bool splitterOnly=std::wstring(GetCommandLineW()).find(L"--splitter-redraw-test")!=std::wstring::npos;
    bool redesignOnly=std::wstring(GetCommandLineW()).find(L"--gui-redesign-test")!=std::wstring::npos;
    bool sideRedrawOnly=std::wstring(GetCommandLineW()).find(L"--side-redraw-test")!=std::wstring::npos;
    bool titleOnly=std::wstring(GetCommandLineW()).find(L"--mylist-title-test")!=std::wstring::npos;
    bool categoryOnly=std::wstring(GetCommandLineW()).find(L"--mylist-category-test")!=std::wstring::npos;
    bool registrationOnly=std::wstring(GetCommandLineW()).find(L"--mylist-registration-test")!=std::wstring::npos;
    bool captionOnly=std::wstring(GetCommandLineW()).find(L"--grid-caption-test")!=std::wstring::npos;
    bool viewerPolishOnly=std::wstring(GetCommandLineW()).find(L"--viewer-polish-test")!=std::wstring::npos;
    bool folderRefreshOnly=std::wstring(GetCommandLineW()).find(L"--folder-refresh-test")!=std::wstring::npos;
    bool informationThemeOnly=std::wstring(GetCommandLineW()).find(L"--information-theme-test")!=std::wstring::npos;
    bool bookmarkOnly=std::wstring(GetCommandLineW()).find(L"--bookmark-icon-test")!=std::wstring::npos;
    auto root=AppDirectory();fs::create_directories(root);std::ofstream report(root/(thumbnailLimitOnly?L"thumbnail-limit-result.txt":displayReuseOnly?L"display-reuse-result.txt":splitterOnly?L"splitter-redraw-result.txt":redesignOnly?L"gui-redesign-result.txt":sideRedrawOnly?L"side-redraw-result.txt":titleOnly?L"mylist-title-result.txt":categoryOnly?L"mylist-category-result.txt":registrationOnly?L"mylist-registration-result.txt":captionOnly?L"grid-caption-result.txt":viewerPolishOnly?L"viewer-polish-result.txt":folderRefreshOnly?L"folder-refresh-result.txt":bookmarkOnly?L"bookmark-icon-result.txt":informationThemeOnly?L"information-theme-result.txt":L"shell-ui-result.txt"));
    auto check=[&](bool good,const char* label){report<<(good?"PASS: ":"FAIL: ")<<label<<std::endl;if(!good)throw std::runtime_error(label);};
    try{
        ShowWindow(app.window,SW_SHOWNOACTIVATE);app.darkTheme=false;ApplyTheme();
        auto pump=[](){MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}};
        auto wait=[&](const std::function<bool()>& done){auto end=GetTickCount64()+15000;while(!done()){pump();if(GetTickCount64()>end)throw std::runtime_error("UI smoke check timed out");Sleep(10);}};
        auto photos=root/L"shell-photos";fs::create_directories(photos);auto photo=photos/L"fixture.png";
        auto res=FindResourceW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(2001),RT_RCDATA);check(res!=nullptr,"embedded image fixture available");{std::ofstream out(photo,std::ios::binary);out.write(static_cast<const char*>(LockResource(LoadResource(GetModuleHandleW(nullptr),res))),SizeofResource(GetModuleHandleW(nullptr),res));}
        OpenFolder(photos.wstring());wait([&]{return !app.folderPending&&app.files.size()==1;});ListView_SetItemState(app.list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);FlushSelectionUpdate();wait([&]{return app.metadataReady;});
        if(thumbnailLimitOnly){RunThumbnailLimitChecks(report);report<<"ALL PASSED"<<std::endl;return 0;}
        if(displayReuseOnly){RunDisplayReuseTests(photo,report);report<<"ALL PASSED"<<std::endl;return 0;}
        if(splitterOnly){RunSplitterRedrawTest(photo,report);report<<"ALL PASSED"<<std::endl;return 0;}
        if(redesignOnly){RunGuiRedesignTests(photo,report);report<<"ALL PASSED"<<std::endl;return 0;}
        if(sideRedrawOnly){RunSideRedrawTests(report);report<<"ALL PASSED"<<std::endl;return 0;}
        if(titleOnly){mylist::TitleUiTest(report);report<<"ALL PASSED"<<std::endl;return 0;}
        if(categoryOnly){mylist::CategoryUiTest(photo,report);report<<"ALL PASSED"<<std::endl;return 0;}
        if(registrationOnly){mylist::RegistrationUiTest(photo,report);report<<"ALL PASSED"<<std::endl;return 0;}
        if(captionOnly){
            GuiShellSelect(0);app.hideFileNames=false;ApplyThumbnailSize(true);
            auto verify=[&](HWND list){
                SetFocus(list);
                SendMessageW(list,WM_UPDATEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
                ListView_SetItemState(list,0,LVIS_FOCUSED,LVIS_FOCUSED|LVIS_SELECTED);
                RECT label{},icon{},client{};
                ListView_GetItemRect(list,0,&label,LVIR_LABEL);ListView_GetItemRect(list,0,&icon,LVIR_ICON);
                GetClientRect(list,&client);
                auto dc=CreateCompatibleDC(nullptr);auto screen=GetDC(list);
                auto bitmap=CreateCompatibleBitmap(screen,std::max(1L,client.right),std::max(1L,client.bottom));
                ReleaseDC(list,screen);auto old=SelectObject(dc,bitmap);
                RECT background{0,0,client.right,client.bottom};
                PaintBackdrop(list,dc,background);
                COLORREF base;
                if(UsesBackdrop(list))base=GetPixel(dc,icon.left+2,label.top+1);
                else base=ThemeListBackground(list);
                DrawImageGridCaption(dc,list,0);
                auto idle=GetPixel(dc,icon.left+2,label.top+1);
                ListView_SetItemState(list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
                DrawImageGridCaption(dc,list,0);
                auto selected=GetPixel(dc,icon.left+2,label.top+1);
                DrawImageGridSelection(dc,list,0,false);
                auto border=GetPixel(dc,icon.left+1,icon.top+1);
                ListView_SetItemState(list,0,0,LVIS_SELECTED);
                DrawImageGridCaption(dc,list,0);
                auto cleared=GetPixel(dc,icon.left+2,label.top+1);
                int focusChanges=0;
                auto edgeY=icon.top+4;
                std::vector<COLORREF> before;
                for(int x=icon.left+4;x<icon.right-4;++x)before.push_back(GetPixel(dc,x,edgeY));
                DrawImageGridSelection(dc,list,0,false);
                for(int x=icon.left+4;x<icon.right-4;++x)focusChanges+=before[x-icon.left-4]!=GetPixel(dc,x,edgeY);
                SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
                check(idle==base&&selected==ThemeSelection()&&cleared==base&&border==ThemeSelection()&&focusChanges>0,
                    "caption selection and deselection restore the correct surface and thumbnail border");
            };
            for(bool dark:{false,true}){app.darkTheme=dark;ApplyTheme();verify(app.list);}
            RequestBackdrop(photo.wstring());wait([&]{return !app.backgroundLoading;});
            verify(app.list);ClearBackdrop();
            ListView_SetItemState(app.list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);FlushSelectionUpdate();
            GuiShellSelect(2);
            mylist::Show(app.window,{photo.wstring()},[&](HWND h){
                SetDlgItemTextW(h,5102,L"表示A確認");SendMessageW(h,WM_COMMAND,5201,0);
                SendMessageW(h,WM_COMMAND,5204,0);
                wait([&]{return ListView_GetItemCount(GetDlgItem(h,5107))==1;});
                for(bool dark:{false,true}){app.darkTheme=dark;ApplyTheme();verify(GetDlgItem(h,5107));}
                mylist::EndEditing();
            },false,true);
            report<<"ALL PASSED"<<std::endl;return 0;
        }
        if(viewerPolishOnly){
            GuiShellSelect(3);
            check(ThemeBackground()==RGB(232,238,245)&&ThemeForeground()==RGB(23,42,67)&&
                ListView_GetBkColor(app.list)==RGB(220,226,234),"normal theme separates panel and gallery surfaces");
            auto dc=CreateCompatibleDC(nullptr);auto bitmap=CreateBitmap(80,32,1,32,nullptr);
            auto oldBitmap=SelectObject(dc,bitmap);
            auto paintShortcut=[&](int index,UINT state,int x,int y){
                DRAWITEMSTRUCT draw{};draw.CtlType=ODT_BUTTON;draw.CtlID=ShellTab+index;
                draw.hwndItem=shellTabs[index];draw.hDC=dc;draw.rcItem={0,0,80,32};draw.itemState=state;
                DrawBrowserButton(&draw);
                return GetPixel(dc,x,y);
            };
            auto idle=paintShortcut(0,ODS_DISABLED,4,4);
            auto selected=paintShortcut(3,0,4,4);
            auto border=paintShortcut(0,0,0,0);
            auto focus=paintShortcut(0,ODS_FOCUS,4,4)!=idle||GetPixel(dc,5,4)!=idle;
            NMCUSTOMDRAW button{};button.hdr.hwndFrom=GetDlgItem(app.shellPane,7418);
            button.hdr.code=NM_CUSTOMDRAW;button.dwDrawStage=CDDS_PREPAINT;button.hdc=dc;button.rc={0,0,80,32};
            const auto pushResult=ThemeNotify(&button.hdr);
            const auto fill=GetPixel(dc,3,3);
            SelectObject(dc,oldBitmap);DeleteObject(bitmap);DeleteDC(dc);
            check(idle==RGB(232,238,245)&&selected==ThemeSelection()&&border==RGB(168,183,200)&&focus,
                "normal shortcut retains selection and focus contrast");
            check(pushResult==CDRF_SKIPDEFAULT&&fill==RGB(242,246,250),"normal setting button has the designated surface");
            app.darkTheme=true;ApplyTheme();
            check(ThemeBackground()==RGB(32,32,32)&&ThemeForeground()==RGB(235,235,235)&&
                ListView_GetBkColor(app.list)==RGB(32,32,32),"night palette retains its existing surfaces");
            app.darkTheme=false;ApplyTheme();
            GuiShellSelect(0);
            RequestBackdrop(photo.wstring());
            wait([&]{return !app.backgroundLoading;});
            check(UsesBackdrop(app.shellPane)&&UsesBackdrop(app.status)&&ListView_GetBkColor(app.list)==CLR_NONE,
                "custom background takes precedence over normal panel, status and gallery fills");
            app.darkTheme=true;ApplyTheme();
            check(UsesBackdrop(app.shellPane)&&ListView_GetBkColor(app.list)==CLR_NONE,
                "custom background remains active in night mode");
            app.darkTheme=false;ClearBackdrop();
            check(ListView_GetBkColor(app.list)==RGB(220,226,234),"clearing custom background restores normal gallery fill");
            ShowFontDialog([&](HWND h){
                SetDlgItemTextW(h,2940,L"#294971");
                SetDlgItemTextW(h,2951,L"#C0AA80");
                SendMessageW(h,WM_COMMAND,IDOK,0);
            });
            std::ifstream saved(app.settings,std::ios::binary);
            auto settings=ParseViewerSettings(std::string(std::istreambuf_iterator<char>(saved),{}));
            saved.close();
            check(ThemeBackground()==RGB(41,73,113)&&ListView_GetBkColor(app.list)==RGB(41,73,113)&&settings.uiColors[1][UiIcon]==RGB(192,170,128),"palette applies and persists both modes");
            GuiShellSelect(4);
            TabCtrl_SetCurSel(app.metadataTabs,0);
            auto stacked=[&](int width){
                app.sideWidth=width;RefreshSummaryLinks();Layout();
                RECT label{},value{};GetWindowRect(app.simpleLabels.front(),&label);GetWindowRect(app.simpleValues.front(),&value);
                return value.top>=label.bottom;
            };
            check(!stacked(460)&&stacked(280),"simple fields stack at narrow width with the default font");

            mylist::StartFolderSlideshow(app.window,{photo.wstring()});
            wait([&]{return mylist::FolderSlideshowShowing(photo.wstring());});
            mylist::CloseFolderSlideshow();
            check(!mylist::FolderSlideshowShowing(photo.wstring())&&app.folder==photos.wstring(),"folder slideshow decodes and closes without switching view");

            GuiShellSelect(2);
            mylist::Show(app.window,{},[&](HWND h){
                check(Text(GetDlgItem(app.shellPane,ShellManage))==L"編集モード：ON"&&IsWindowVisible(h)&&!IsWindowVisible(app.list),"editing toggle updates immediately");
                GuiShellSelect(0);
                check(!IsWindowVisible(h)&&IsWindowVisible(app.list)&&!GuiShellManaging(),"file category restores browsing");
                GuiShellSelect(2);
                check(!IsWindow(h)&&IsWindowVisible(app.list)&&!GuiShellManaging(),"returning to mylist category keeps editing OFF after File navigation");
                mylist::EndEditing();
            },false,true);
            check(Text(GetDlgItem(app.shellPane,ShellManage))==L"編集モード：OFF"&&IsWindowVisible(app.list),"editing toggle restores OFF");
            for(int mode=0;mode<=2;++mode){
                MetadataDb db;
                db.Configure(root/(L"sampling-"+std::to_wstring(mode)),{true,0,100},[](const std::wstring& path){MdbRecord row;row.path=path;return row;},{});
                db.ConfigureAutomatic(true,mode);
                for(int i=0;i<10;++i){auto file=photos/(L"sample-"+std::to_wstring(i)+L".png");if(!fs::exists(file))fs::copy_file(photo,file);db.QueueAutomatic(file.wstring());db.QueueAutomatic(file.wstring());}
                db.WaitIdle();
                check(db.Status().parsed==(mode==0?1u:mode==1?2u:10u),"MDB samples distinct revisions at the configured rate");
                db.ConfigureAutomatic(false,mode);db.QueueAutomatic(photo.wstring());db.WaitIdle();
                check(db.Status().parsed==(mode==0?1u:mode==1?2u:10u),"MDB auto off stops passive writes");
                db.Stop();
            }
            report<<"ALL PASSED"<<std::endl;return 0;
        }
        if(folderRefreshOnly){
            GuiShellSelect(0);
            SendMessageW(app.shellPane,WM_VSCROLL,SB_BOTTOM,0);
            auto input=GetDlgItem(app.shellPane,RefreshMinutes);
            auto checkbox=GetDlgItem(app.shellPane,RefreshEnabled);
            RECT label{},number{},unit{},toggle{},placement{};
            GetWindowRect(GetDlgItem(app.shellPane,RefreshLabel),&label);
            GetWindowRect(input,&number);GetWindowRect(GetDlgItem(app.shellPane,RefreshUnit),&unit);
            GetWindowRect(checkbox,&toggle);GetWindowRect(app.placement,&placement);
            check(label.top>placement.top&&label.top==number.top&&number.top==unit.top&&unit.top==toggle.top&&
                label.right<=number.left&&number.right<=unit.left&&unit.right<=toggle.left,"file category ends with ordered controls on one row");
            auto saved=[](){
                std::ifstream input(app.settings,std::ios::binary);
                return ParseViewerSettings(std::string(std::istreambuf_iterator<char>(input),{}));
            };
            TickFolderRefresh(false);
            check(Text(input)==L"1"&&app.folderRefreshInterval==60000&&!app.folderRefreshPending,"default is enabled with a one minute interval");
            TickFolderRefresh(true);
            check(app.folderRefreshInterval==10000&&!app.folderRefreshPending,"recording switches the scheduled interval to ten seconds");
            TickFolderRefresh(false);
            check(app.folderRefreshInterval==60000&&!app.folderRefreshPending,"leaving recording restores the normal interval");
            SetWindowTextW(input,L"3");check(app.folderRefreshMinutes==1,"typing does not apply");
            SendMessageW(input,WM_KEYDOWN,VK_RETURN,0);
            TickFolderRefresh(false);
            check(saved().folderRefreshMinutes==3&&app.folderRefreshInterval==180000,"Enter applies, saves and reschedules");
            SetWindowTextW(input,L"2");
            SendMessageW(app.shellPane,WM_COMMAND,MAKEWPARAM(RefreshMinutes,EN_KILLFOCUS),reinterpret_cast<LPARAM>(input));
            check(saved().folderRefreshMinutes==2,"focus loss applies and saves");
            SetWindowTextW(input,L"0");SendMessageW(input,WM_KEYDOWN,VK_RETURN,0);
            check(Text(input)==L"2"&&saved().folderRefreshMinutes==2,"invalid minutes restore the saved setting");
            auto scan=[&]{
                TickFolderRefresh(false);
                app.folderRefreshDue=GetTickCount64();
                TickFolderRefresh(false);
                wait([&]{return !app.folderRefreshPending;});
            };
            auto added=photos/L"added.png";
            fs::copy_file(photo,added);
            SendMessageW(checkbox,BM_CLICK,0,0);scan();
            check(!saved().folderRefreshEnabled&&app.files.size()==1,"disabled stops folder scanning and persists");
            SendMessageW(checkbox,BM_CLICK,0,0);
            auto writer=CreateFileW(added.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
            check(writer!=INVALID_HANDLE_VALUE,"fixture holds a write handle");
            scan();CloseHandle(writer);
            check(app.files.size()==1,"files open for writing are deferred");
            wait([&]{return app.thumbnailDone[0]&&app.itemSlots[0]>=0;});
            int slot=app.itemSlots[0];
            auto history=app.recent;
            scan();
            check(app.files.size()==2&&app.recent==history,"new image is inserted without updating folder history");
            auto selected=ListView_GetNextItem(app.list,-1,LVNI_SELECTED);
            check(selected>=0&&app.files[selected]==photo.wstring()&&app.itemSlots[selected]==slot,"selection and displayed thumbnail survive insertion");
            auto generation=app.thumbnailGeneration;scan();
            check(app.thumbnailGeneration==generation,"unchanged directory does not rebuild the list");
            StartSearch(L"added");wait([&]{return !app.searching&&app.files.size()==1;});
            fs::copy_file(photo,photos/L"added-second.png");
            fs::copy_file(photo,photos/L"other.png");
            scan();
            check(app.files.size()==2&&app.allFiles.size()==4&&app.appliedQuery==L"added","only new search matches enter the filtered list");
            app.mdbEnabled=true;ConfigureMdb();
            RequestCategory(5);
            wait([&]{return !app.searching&&!app.sorting&&app.mdbRows.size()==2;});
            fs::copy_file(photo,photos/L"added-third.png");
            scan();
            check(app.mdbRows.size()==3&&app.displayCategoryMode==5&&app.appliedQuery==L"added","MDB updates the current classification and keeps the search");
            auto other=root/L"refresh-other";fs::create_directories(other);
            fs::copy_file(photo,photos/L"added-stale.png");
            app.folderRefreshDue=GetTickCount64();TickFolderRefresh(false);
            OpenFolder(other.wstring());
            wait([&]{return !app.folderPending&&!app.folderRefreshPending;});
            check(app.folder==other.wstring()&&app.files.empty(),"switching folders discards prior scan results");
            report<<"ALL PASSED"<<std::endl;
            return 0;
        }
        if(bookmarkOnly){
            struct ResetProbe{~ResetProbe(){bookmarkMenuProbe={};}} resetProbe;
            app.layout=L"right";app.sideWidth=400;SetWindowPos(app.window,nullptr,0,0,960,720,SWP_NOMOVE|SWP_NOZORDER);GuiShellSelect(0);
            auto star=GetDlgItem(app.shellPane,7037);auto folder=app.folder;auto other=root/L"bookmark-other";fs::create_directories(other);
            SetWindowTextW(app.path,other.c_str());SendMessageW(star,BM_CLICK,0,0);
            check(app.bookmarks.size()==1&&SameFolderAddress(app.bookmarks.front(),folder),"left click bookmarks displayed folder, not pending address text");
            auto drawPixel=[&](){auto dc=CreateCompatibleDC(nullptr);auto screen=GetDC(nullptr);auto image=CreateCompatibleBitmap(screen,16,16);ReleaseDC(nullptr,screen);auto old=SelectObject(dc,image);DRAWITEMSTRUCT draw{};draw.CtlID=7037;draw.CtlType=ODT_BUTTON;draw.hwndItem=star;draw.hDC=dc;GetClientRect(star,&draw.rcItem);SendMessageW(app.shellPane,WM_DRAWITEM,7037,reinterpret_cast<LPARAM>(&draw));auto color=GetPixel(dc,4,4);SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);return color;};
            for(bool night:{false,true}){app.darkTheme=night;ApplyTheme();Layout();check(drawPixel()==RGB(255,152,0),"registered bookmark has orange background in both themes");CaptureV0412Ui(root/(night?L"bookmark-icon-night.png":L"bookmark-icon-light.png"),app.window);}
            bool contextOpened=false;
            bookmarkMenuProbe=[&](HMENU menu,HWND anchor){contextOpened=anchor==star&&GetMenuState(menu,1000,MF_BYCOMMAND)!=UINT(-1);};
            SendMessageW(star,WM_RBUTTONUP,0,0);check(contextOpened&&app.bookmarks.size()==1,"right click opens existing bookmark list without toggling");
            OpenFolder(other.wstring());wait([&]{return !app.folderPending&&SameFolderAddress(app.folder,other.wstring());});check(drawPixel()==ThemeBackground(),"navigation to unregistered folder clears orange background");
            OpenFolder(folder);wait([&]{return !app.folderPending&&SameFolderAddress(app.folder,folder);});check(drawPixel()==RGB(255,152,0),"returning to bookmarked folder restores orange background");
            for(int state=0;state<3;++state){app.folder=state==0?L"":folder;app.folderPending=state==1;app.mylistView=state==2;SendMessageW(star,BM_CLICK,0,0);check(app.bookmarks.size()==1,"unloaded, loading and mylist views cannot toggle bookmarks");contextOpened=false;SendMessageW(star,WM_CONTEXTMENU,reinterpret_cast<WPARAM>(star),-1);check(contextOpened&&app.bookmarks.size()==1,"bookmark list remains available while left operation is unavailable");}
            app.folder=folder;app.folderPending=false;app.mylistView=false;app.bookmarks.front()=folder+L"\\";SendMessageW(star,BM_CLICK,0,0);
            check(app.bookmarks.empty()&&drawPixel()==ThemeBackground(),"left click removes matching normalized bookmark and resets background");
            {std::ifstream in(app.settings,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(in)),{});check(ParseViewerSettings(bytes).bookmarks.empty(),"bookmark removal persists in existing settings");}
            report<<"ALL PASSED"<<std::endl;return 0;
        }
        if(informationThemeOnly){
            app.layout=L"right";app.sideWidth=280;SetAppFont(L"",18,false);SetWindowPos(app.window,nullptr,0,0,960,720,SWP_NOMOVE|SWP_NOZORDER);
            for(bool night:{false,true}){
                app.darkTheme=night;ApplyTheme();GuiShellSelect(4);TabCtrl_SetCurSel(app.metadataTabs,0);Layout();pump();
                HDC dc=CreateCompatibleDC(nullptr);auto screen=GetDC(nullptr);auto bitmap=CreateCompatibleBitmap(screen,16,16);ReleaseDC(nullptr,screen);auto old=SelectObject(dc,bitmap);RECT rect{0,0,16,16};FillRect(dc,&rect,GetSysColorBrush(COLOR_BTNFACE));
                SendMessageW(app.simple,WM_ERASEBKGND,reinterpret_cast<WPARAM>(dc),0);auto background=GetPixel(dc,8,8);SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
                check(background==ThemeBackground(),"simple panel gaps use current theme background");
                check((GetWindowLongPtrW(app.sideSelector,GWL_STYLE)&CBS_OWNERDRAWFIXED)!=0,"information selector uses theme drawing");
                CaptureV0412Ui(root/(night?L"information-simple-night.png":L"information-simple-light.png"),app.window);
                TabCtrl_SetCurSel(app.metadataTabs,app.mdbEnabled?4:3);Layout();pump();auto log=GetDlgItem(app.side,2702);
                check(COLORREF(SendMessageW(log,EM_SETBKGNDCOLOR,0,ThemeBackground()))==ThemeBackground(),"observation document background follows theme");
                auto colorDc=CreateCompatibleDC(nullptr);ThemeControlColor(colorDc,log);check(GetBkColor(colorDc)==ThemeBackground(),"observation control painting uses same background");DeleteDC(colorDc);
                check((GetWindowLongPtrW(GetDlgItem(app.side,2701),GWL_STYLE)&CBS_OWNERDRAWFIXED)!=0,"observation selector uses theme drawing");
                CaptureV0412Ui(root/(night?L"information-observation-night.png":L"information-observation-light.png"),app.window);
            }
            report<<"ALL PASSED"<<std::endl;return 0;
        }
        SetWindowPos(app.window,nullptr,0,0,1280,720,SWP_NOMOVE|SWP_NOZORDER);GuiShellSelect(0);
        SetWindowTextW(app.path,L"入力保持テスト");SetWindowTextW(app.searchEdit,L"未実行検索");GuiShellSelect(3);GuiShellSelect(0);
        check(Text(app.path)==L"入力保持テスト"&&Text(app.searchEdit)==L"未実行検索","switching categories preserves pending input");
        check(SelectedImageCount()==1,"category changes preserve image selection");GuiShellSelect(4);wait([&]{return app.previewDedicated;});check(!app.previewPixels.data.empty(),"opening information loads bounded preview without reselecting");check(ListView_GetSelectedCount(app.list)==1,"preview completion preserves actual ListView selection");GuiShellSelect(0);
        CaptureV0412Ui(root/L"shell-file-light.png",app.window);
        for(auto edge:{L"right",L"left",L"bottom"}){
            app.layout=edge;SetWindowPos(app.window,nullptr,0,0,960,540,SWP_NOMOVE|SWP_NOZORDER);
            for(int cat=0;cat<5;++cat){GuiShellSelect(cat);pump();auto area=GuiShellContent();check(area.right>area.left&&area.bottom>area.top,"minimum-size content remains available");}
            GuiShellCommand(ShellToggle,0);check(!IsWindowVisible(app.shellPane)&&IsWindowVisible(app.shellToggle),"collapse keeps recovery control");GuiShellCommand(ShellToggle,0);
        }
        app.layout=L"none";Layout();GuiShellCommand(ShellToggle,0);check(app.layout==L"bottom"&&!app.shellCollapsed,"hidden shell restores previous edge");
        GuiShellSelect(4);TabCtrl_SetCurSel(app.metadataTabs,2);Layout();check(!SidePreviewEnabled(),"OCR does not request photo preview");GuiShellSelect(0);GuiShellSelect(4);check(TabCtrl_GetCurSel(app.metadataTabs)==2,"information subtab survives category switch");TabCtrl_SetCurSel(app.metadataTabs,0);
        app.shellCollapsed=true;SaveSettings();{std::ifstream in(app.settings,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(in)),{});auto parsed=ParseViewerSettings(bytes);check(parsed.shellCollapsed&&parsed.shellCategory==4&&parsed.shellEdge==L"bottom","shell settings round-trip");}
        app.layout=L"right";app.shellCollapsed=false;SetWindowPos(app.window,nullptr,0,0,1280,720,SWP_NOMOVE|SWP_NOZORDER);GuiShellSelect(2);
        mylist::Show(app.window,{photo.wstring()},[&](HWND h){
            SetDlgItemTextW(h,5102,L"GUI刷新確認");SendMessageW(h,WM_COMMAND,5201,0);SendMessageW(h,WM_COMMAND,5204,0);wait([&]{return ListView_GetItemCount(GetDlgItem(h,5107))==1;});
            Layout();check(IsWindowVisible(app.shellPane)&&GuiShellManaging(),"management coexists with operation shell");
            auto grid=GetDlgItem(h,5107);RECT r{};GetWindowRect(grid,&r);MapWindowPoints(nullptr,app.window,reinterpret_cast<POINT*>(&r),2);auto main=GuiShellContent();check(r.left==main.left&&r.right==main.right,"management thumbnails occupy main area");
            GuiShellSelect(4);check(IsWindowVisible(app.side),"information remains reachable during management");check(!IsWindowVisible(GetDlgItem(h,5102)),"inactive management controls are removed from keyboard navigation");GuiShellSelect(2);
            ListView_SetItemState(grid,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);pump();
            CaptureV0412Ui(root/L"shell-mylist-light.png",app.window);mylist::EndEditing();
        },false,true);
        check(!GuiShellManaging()&&IsWindowVisible(app.list)&&!app.closing,"leaving edit mode returns to browsing without closing app");
        app.darkTheme=true;ApplyTheme();GuiShellSelect(3);CaptureV0412Ui(root/L"shell-settings-night.png",app.window);
        app.layout=L"bottom";SetWindowPos(app.window,nullptr,0,0,960,540,SWP_NOMOVE|SWP_NOZORDER);GuiShellSelect(1);CaptureV0412Ui(root/L"shell-bottom-minimum.png",app.window);
        report<<"ALL PASSED"<<std::endl;return 0;
    }catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;return 1;}
}
