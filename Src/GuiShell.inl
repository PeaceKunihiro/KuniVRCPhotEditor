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

#ifdef KUNI_ENABLE_TESTS
std::function<void(HMENU,HWND)> bookmarkMenuProbe;
#endif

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
void ShellBookmarkMenu(HWND anchor){auto menu=BuildBookmarkMenu();
#ifdef KUNI_ENABLE_TESTS
if(bookmarkMenuProbe){bookmarkMenuProbe(menu,anchor);DestroyMenu(menu);}else
#endif
ShellPopup(menu,anchor,RunBookmarkMenuAction);}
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
        try{app.previewSourceKey=ThumbnailCache::Key(app.files[app.selected]);Job job{JobKind::Preview,app.generation,app.selection,app.selected,app.files[app.selected]};job.width=1024;job.sourceKey=app.previewSourceKey;Queue(std::move(job),true);}catch(...){}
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
    for(auto e:std::vector<std::tuple<int,int,const wchar_t*>>{{0,19,L"背景画像…"},{0,20,L"背景画像を解除"},{0,18,L"フォント…"},{0,6,L"ナイトモード"},{0,15,L"ページを開くボタン"},{1,8,L"記録設定…"},{1,13,L"常駐モード"},{1,14,L"常駐OCR（次回記録開始から）"},{2,25,L"画像アプリ起動設定…"},{2,22,L"エクスポート設定…"},{2,2,L"フォルダー履歴保存"},{2,3,L"自動バックアップ"},{2,4,L"バックアップ作成数上限…"},{2,5,L"バックアップ削除…"},{2,21,L"旧バックアップを移行…"},{2,26,L"上書き中断の確認…"},{3,1,L"キャッシュ設定…"},{4,24,L"パフォーマンス…"},{5,101,L"更新確認…"},{5,102,L"簡単な使い方…"},{5,103,L"ライセンス情報…"}}){int action=std::get<1>(e);bool toggle=action==2||action==3||action==6||action==13||action==14||action==15;ShellAdd(3,7400+action,std::get<2>(e),std::get<0>(e),toggle?BS_AUTOCHECKBOX:BS_PUSHBUTTON);}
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

#ifdef KUNI_ENABLE_TESTS
#include "Tests/GuiShellTests.inl"
#endif
