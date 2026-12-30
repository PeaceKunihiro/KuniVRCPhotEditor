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
int GuiShellTest(GuiTestMode mode){
    const bool thumbnailLimitOnly=mode==GuiTestMode::ThumbnailLimit;
    const bool displayReuseOnly=mode==GuiTestMode::DisplayReuse;
    const bool splitterOnly=mode==GuiTestMode::SplitterRedraw;
    const bool redesignOnly=mode==GuiTestMode::Redesign;
    const bool sideRedrawOnly=mode==GuiTestMode::SideRedraw;
    const bool titleOnly=mode==GuiTestMode::MyListTitle;
    const bool categoryOnly=mode==GuiTestMode::MyListCategory;
    const bool registrationOnly=mode==GuiTestMode::MyListRegistration;
    const bool captionOnly=mode==GuiTestMode::GridCaption;
    const bool viewerPolishOnly=mode==GuiTestMode::ViewerPolish;
    const bool folderRefreshOnly=mode==GuiTestMode::FolderRefresh;
    const bool informationThemeOnly=mode==GuiTestMode::InformationTheme;
    const bool bookmarkOnly=mode==GuiTestMode::Bookmark;
    auto root=AppDirectory();fs::create_directories(root);TestReport report(root/(thumbnailLimitOnly?L"thumbnail-limit-result.txt":displayReuseOnly?L"display-reuse-result.txt":splitterOnly?L"splitter-redraw-result.txt":redesignOnly?L"gui-redesign-result.txt":sideRedrawOnly?L"side-redraw-result.txt":titleOnly?L"mylist-title-result.txt":categoryOnly?L"mylist-category-result.txt":registrationOnly?L"mylist-registration-result.txt":captionOnly?L"grid-caption-result.txt":viewerPolishOnly?L"viewer-polish-result.txt":folderRefreshOnly?L"folder-refresh-result.txt":bookmarkOnly?L"bookmark-icon-result.txt":informationThemeOnly?L"information-theme-result.txt":L"shell-ui-result.txt"));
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
