#include "ImageDecode.h"
#include "ViewerRuntime.h"
#include "ImageGridAppearance.h"
HMENU BuildViewMenu();
void RunViewAction(UINT);
#include <windowsx.h>
#include <imm.h>
#pragma comment(lib,"msimg32.lib")
namespace {
struct Artwork {HBITMAP bitmap=nullptr,tinted[3]{}; COLORREF colors[3]{CLR_INVALID,CLR_INVALID,CLR_INVALID}; const BYTE* rgba=nullptr;UINT width=0,height=0;RECT source{};~Artwork(){if(bitmap)DeleteObject(bitmap);for(auto image:tinted)if(image)DeleteObject(image);}};
Artwork& Art(int resource){
    static Artwork icons[12];auto& art=icons[resource-2001];if(art.bitmap)return art;
    auto module=GetModuleHandleW(nullptr);auto found=FindResourceW(module,MAKEINTRESOURCEW(resource),RT_RCDATA);if(!found)return art;
    auto data=LockResource(LoadResource(module,found));auto length=SizeofResource(module,found);Pixels pixels;try{pixels=image::LoadMemory(static_cast<BYTE*>(data),length,256,256);}catch(...){return art;}BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=pixels.width;info.bmiHeader.biHeight=-LONG(pixels.height);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* bits=nullptr;
    art.bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);if(art.bitmap){memcpy(bits,pixels.data.data(),pixels.data.size());art.rgba=static_cast<const BYTE*>(bits);art.width=pixels.width;art.height=pixels.height;art.source={0,0,LONG(art.width),LONG(art.height)};
        if(resource!=2001){RECT bounds{LONG(art.width),LONG(art.height),0,0};for(UINT y=0;y<art.height;++y)for(UINT x=0;x<art.width;++x)if(pixels.data[(size_t(y)*art.width+x)*4+3]){bounds.left=std::min(bounds.left,LONG(x));bounds.top=std::min(bounds.top,LONG(y));bounds.right=std::max(bounds.right,LONG(x+1));bounds.bottom=std::max(bounds.bottom,LONG(y+1));}if(bounds.right>bounds.left&&bounds.bottom>bounds.top)art.source=bounds;}
    }return art;
}
HBITMAP TintedArt(Artwork& art,int state){
    const auto color=ThemeIconColor(state==1,state==2);
    if(art.tinted[state]&&art.colors[state]==color)return art.tinted[state];
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),LONG(art.width),-LONG(art.height),1,32,BI_RGB};
    void* bits=nullptr;
    auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap)return art.bitmap;
    auto pixels=static_cast<BYTE*>(bits);
    for(size_t i=0;i<size_t(art.width)*art.height*4;i+=4){
        auto alpha=art.rgba[i+3];
        pixels[i]=BYTE(GetBValue(color)*alpha/255);
        pixels[i+1]=BYTE(GetGValue(color)*alpha/255);
        pixels[i+2]=BYTE(GetRValue(color)*alpha/255);
        pixels[i+3]=alpha;
    }
    if(art.tinted[state])DeleteObject(art.tinted[state]);
    art.tinted[state]=bitmap;art.colors[state]=color;
    return bitmap;
}
void PaintArt(HDC target,RECT rect,int resource,int state=-1){auto& art=Art(resource);if(!art.bitmap)return;auto source=art.source;int sw=source.right-source.left,sh=source.bottom-source.top;double scale=std::min(double(rect.right-rect.left)/sw,double(rect.bottom-rect.top)/sh);int w=int(sw*scale),h=int(sh*scale);HDC dc=CreateCompatibleDC(target);auto old=SelectObject(dc,state<0?art.bitmap:TintedArt(art,state));BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};AlphaBlend(target,rect.left+(rect.right-rect.left-w)/2,rect.top+(rect.bottom-rect.top-h)/2,w,h,dc,source.left,source.top,sw,sh,blend);SelectObject(dc,old);DeleteDC(dc);}
}
BrowserItemKind ItemKind(int index){return index>=0&&index<int(app.files.size())&&app.folderItems.count(app.files[index])?BrowserItemKind::Folder:BrowserItemKind::Image;}
int SelectedImageCount(){if(app.selectionCountsDirty){app.selectedImageCount=app.selectedFolderCount=0;std::unordered_set<std::wstring> seen;int i=-1;if(app.list)while((i=ListView_GetNextItem(app.list,i,LVNI_SELECTED))>=0){if(IsFolderItem(i))++app.selectedFolderCount;else if(seen.insert(PathKeyForMdb(app.files[i])).second)++app.selectedImageCount;}app.selectionCountsDirty=false;}return app.selectedImageCount;}
namespace {
LRESULT CALLBACK ArrowKeys(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){if(message==WM_KEYDOWN&&wp==VK_RETURN){if(!(lp&(1LL<<30)))SendMessageW(window,BM_CLICK,0,0);return 0;}if(message==WM_NCDESTROY)RemoveWindowSubclass(window,ArrowKeys,id);return DefSubclassProc(window,message,wp,lp);}
}
void CreateBrowserTooltips(){auto tooltip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_ALWAYSTIP,0,0,0,0,app.window,nullptr,GetModuleHandleW(nullptr),nullptr);for(int id:{HistoryBack,HistoryForward,OpenPath,Bookmarks,Options,Help,SortMenu,Browse,ViewMenu,CategoryMenu,SearchMode,MyListsMenu}){auto button=AppControl(id);SetWindowSubclass(button,ArrowKeys,423,0);TOOLINFOW info{sizeof(info)};info.uFlags=TTF_IDISHWND|TTF_SUBCLASS;info.hwnd=app.window;info.uId=reinterpret_cast<UINT_PTR>(button);info.lpszText=const_cast<wchar_t*>(id==OpenPath?L"ロード":id==HistoryBack?L"戻る (Alt+←)":id==HistoryForward?L"進む (Alt+→)":id==Bookmarks?L"ブックマーク":id==Options?L"設定":id==Help?L"その他":id==MyListsMenu?L"マイリスト管理・リスト表示":id==ViewMenu?L"表示切替A/B・サイドビュー配置":id==CategoryMenu?L"MDB分類":id==SearchMode?L"検索対象を切り替え":id==SortMenu?L"通常一覧の並び順":L"フォルダー");SendMessageW(tooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&info));}}
bool IsFolderItem(int index){return ItemKind(index)==BrowserItemKind::Folder;}
bool ShowImage(const std::wstring& path){return app.showBackupImages||!SearchContains(fs::path(path).filename().wstring(),L"AB_");}
bool BrowserImageExtension(const fs::path& path){
    const auto extension=path.extension().wstring();
    return Same(extension,L".png")||Same(extension,L".jpg")||Same(extension,L".jpeg")||Same(extension,L".webp");
}
std::vector<std::wstring> VisibleImages(){std::vector<std::wstring> images;std::unordered_set<std::wstring> seen;for(size_t i=0;i<app.files.size();++i)if(!IsFolderItem(int(i))&&seen.insert(PathKeyForMdb(app.files[i])).second)images.push_back(app.files[i]);return images;}
void CommitNavigation(const std::wstring& path,int position){
    if(position>=0&&position<int(app.navigation.size())&&Same(app.navigation[position],path))app.navigationIndex=position;
    else if(app.navigationIndex<0||app.navigationIndex>=int(app.navigation.size())||!Same(app.navigation[app.navigationIndex],path)){
        app.navigation.resize(size_t(app.navigationIndex+1));app.navigation.push_back(path);if(app.navigation.size()>HistoryLimit)app.navigation.erase(app.navigation.begin());app.navigationIndex=int(app.navigation.size())-1;
    }UpdateNavigationControls();
}
void UpdateNavigationControls(){if(auto star=AppControl(7037))InvalidateRect(star,nullptr,FALSE);bool ready=!app.folder.empty()&&!app.folderPending&&!app.saving&&!app.backupBusy&&!app.sorting&&!app.batchLoading;EnableWindow(AppControl(HistoryBack),ready&&app.navigationIndex>0);EnableWindow(AppControl(HistoryForward),ready&&app.navigationIndex>=0&&app.navigationIndex+1<int(app.navigation.size()));}
void NavigateHistory(int direction){if(!IsWindowEnabled(app.window))return;UpdateNavigationControls();auto button=AppControl(direction<0?HistoryBack:HistoryForward);if(!IsWindowEnabled(button))return;int position=app.navigationIndex+(direction<0?-1:1);OpenFolder(app.navigation[position],false,L"",true,position);}
void OpenBrowserItem(int index){if(app.folderPending)return;if(index<0||index>=int(app.files.size()))return;if(IsFolderItem(index))OpenFolder(app.files[index]);else RequestPhotos(index);}
void ToggleBackupImages(){if(app.folderPending||app.saving||app.backupBusy||app.sorting||app.batchLoading)return;FlushSelectionUpdate();if(!GuardTransition([]{ToggleBackupImages();}))return;auto preserve=app.selected>=0?app.files[app.selected]:L"";app.restoreSelection=SelectedFiles();auto query=app.searching?app.searchQuery:app.appliedQuery;CancelSearch();app.showBackupImages=!app.showBackupImages;SaveSettings();if(query.empty()){app.appliedQuery.clear();CommitDisplay(app.allFiles,preserve);}else StartSearch(query,preserve);}
void DrawFolderIcon(HDC dc,int index){RECT r{};if(ListView_GetItemRect(app.list,index,&r,LVIR_ICON)){InflateRect(&r,-4,-4);auto label=r;if(app.hideFileNames)r.bottom=std::max(r.top+1,r.bottom-18);PaintArt(dc,r,2001);if(app.hideFileNames){label.top=label.bottom-18;SetBkMode(dc,TRANSPARENT);SetTextColor(dc,ThemeForeground());auto name=fs::path(app.files[index]).filename().wstring();DrawTextW(dc,name.c_str(),-1,&label,DT_SINGLELINE|DT_CENTER|DT_END_ELLIPSIS|DT_NOPREFIX);}}}
bool DrawBrowserButton(DRAWITEMSTRUCT* draw){
    int resource=draw->CtlID==OpenPath?2004:draw->CtlID==HistoryBack?2002:draw->CtlID==HistoryForward?2003:draw->CtlID==Bookmarks?2006:draw->CtlID==Options?2007:draw->CtlID==Help?2008:draw->CtlID==SortMenu?2009:draw->CtlID==Browse?2010:0;
    bool index=draw->CtlID>=7000&&draw->CtlID<7005;
    if(index){const int resources[]{2011,2009,2006,2007,2012};resource=resources[draw->CtlID-7000];}
    if(!resource)return false;int saved=SaveDC(draw->hDC);auto r=draw->rcItem;
    bool selected=(draw->itemState&ODS_SELECTED)||(index&&int(draw->CtlID)-7000==app.shellCategory);
    auto brush=CreateSolidBrush(selected?ThemeSelection():ThemeBackground());if(UsesBackdrop(draw->hwndItem))PaintBackdrop(draw->hwndItem,draw->hDC,r);else FillRect(draw->hDC,&r,brush);DeleteObject(brush);auto selectedBorder=selected?CreateSolidBrush(ThemeSelectionText()):nullptr;
    auto idleBorder=CreateSolidBrush(ThemeButtonBorder(GetSysColor(COLOR_GRAYTEXT)));
    FrameRect(draw->hDC,&r,selectedBorder?selectedBorder:idleBorder);
    DeleteObject(idleBorder);
    if(index&&selectedBorder){auto inside=r;InflateRect(&inside,-2,-2);FrameRect(draw->hDC,&inside,selectedBorder);}
    if(selectedBorder)DeleteObject(selectedBorder);InflateRect(&r,-4,-4);if(index){static const wchar_t* labels[]{L"ファイル",L"表示",L"マイリスト",L"設定",L"画像情報"};auto icon=r;int size=std::min(28,std::max(12,int(r.bottom-r.top)-UiLineHeight()*2-4));icon.left=(r.left+r.right-size)/2;icon.right=icon.left+size;icon.bottom=icon.top+size;if(app.layout!=L"bottom")PaintArt(draw->hDC,icon,resource,draw->itemState&ODS_DISABLED?2:selected?1:0);auto label=r;label.top=icon.bottom+2;SelectObject(draw->hDC,selected?UiBoldFont():UiFont());SetBkMode(draw->hDC,TRANSPARENT);SetTextColor(draw->hDC,selected?ThemeIconColor(true,false):ThemeForeground());std::wstring name=labels[draw->CtlID-7000];if(app.layout==L"bottom"){icon=r;icon.left+=8;icon.right=icon.left+24;icon.top=(r.top+r.bottom-24)/2;icon.bottom=icon.top+24;PaintArt(draw->hDC,icon,resource,draw->itemState&ODS_DISABLED?2:selected?1:0);label=r;label.left=icon.right+8;DrawTextW(draw->hDC,name.c_str(),-1,&label,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);}else{if(name.size()>3)name.insert(name.size()/2,L"\n");DrawTextW(draw->hDC,name.c_str(),-1,&label,DT_CENTER|DT_NOPREFIX);}}else PaintArt(draw->hDC,r,resource,draw->itemState&ODS_DISABLED?2:selected?1:0);if(draw->itemState&ODS_FOCUS)DrawFocusRect(draw->hDC,&r);RestoreDC(draw->hDC,saved);return true;
}
bool BrowserInput(const MSG& message){if(message.hwnd!=app.window&&!IsChild(app.window,message.hwnd))return false;if(!IsWindowEnabled(app.window))return false;int direction=0;if(message.message==WM_SYSKEYDOWN&&(message.lParam&(1LL<<29))){if(message.wParam==VK_LEFT)direction=-1;if(message.wParam==VK_RIGHT)direction=1;}if(message.message==WM_KEYDOWN){if(message.wParam==VK_BROWSER_BACK)direction=-1;if(message.wParam==VK_BROWSER_FORWARD)direction=1;}if(message.message==WM_XBUTTONUP)direction=GET_XBUTTON_WPARAM(message.wParam)==XBUTTON1?-1:1;if(!direction)return false;if(!(message.message!=WM_XBUTTONUP&&(message.lParam&(1LL<<30))))NavigateHistory(direction);return true;}

std::wstring FolderPickerStart(){for(auto& candidate:std::vector<std::wstring>{Text(app.path),app.folder})try{if(!candidate.empty()){auto normalized=Normalize(candidate);std::error_code error;if(fs::is_directory(normalized,error))return normalized;}}catch(...){}return {};}
void ToggleFileNames(){
    FlushSelectionUpdate();int focused=ListView_GetNextItem(app.list,-1,LVNI_FOCUSED);POINT scroll{};ListView_GetOrigin(app.list,&scroll);auto previous=app.hideFileNames;auto generation=app.thumbnailGeneration;
    app.hideFileNames=!previous;ApplyThumbnailSize(true);
    if(generation==app.thumbnailGeneration){app.hideFileNames=previous;return;}
    Layout();if(focused>=0)ListView_EnsureVisible(app.list,focused,FALSE);else ListView_Scroll(app.list,0,scroll.y);
    ScheduleThumbnails();
}

void DrawTileSelection(HDC dc,int index){DrawImageGridSelection(dc,app.list,index,app.hideFileNames);}

void DrawMdbBadge(HDC dc,int index){if(!MdbDuplicateRow(index))return;RECT r{};if(!ListView_GetItemRect(app.list,index,&r,LVIR_ICON))return;int side=std::clamp(int((r.right-r.left)/4),16,32);r.left=r.right-side-2;r.top=r.bottom-side-2;r.right-=2;r.bottom-=2;PaintArt(dc,r,2005);}

HMENU BuildAddressMenu(HWND h,const std::vector<std::wstring>& history){
        auto menu=CreatePopupMenu(),recent=CreatePopupMenu();
        bool enabled=IsWindowEnabled(h);
        for(auto item:std::vector<std::pair<UINT,const wchar_t*>>{{WM_UNDO,L"元に戻す"},{WM_CUT,L"切り取り"},{WM_COPY,L"コピー"},{WM_PASTE,L"貼り付け"},{WM_CLEAR,L"削除"},{EM_SETSEL,L"すべて選択"}})
            AppendMenuW(menu,MF_STRING|(enabled?0:MF_GRAYED),item.first,item.second);
        for(size_t i=0;i<history.size();++i){
            auto label=history[i];size_t pos=0;
            while((pos=label.find(L"&",pos))!=std::wstring::npos){label.insert(pos,L"&");pos+=2;}
            AppendMenuW(recent,MF_STRING|(enabled?0:MF_GRAYED),10000+UINT(i),label.c_str());
        }
        if(history.empty())AppendMenuW(recent,MF_STRING|MF_GRAYED,0,L"履歴なし");
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(recent),L"履歴");
    return menu;
}
LRESULT CALLBACK AddressEditProc(HWND h,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){
    if(message==WM_CONTEXTMENU){
        auto history=app.recent;
        auto menu=BuildAddressMenu(h,history);
        POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(point.x==-1&&point.y==-1){RECT r{};GetWindowRect(h,&r);point={r.left,r.bottom};}
        auto action=TrackUiMenu(menu,TPM_RETURNCMD,point.x,point.y,app.window,nullptr);
        DestroyMenu(menu);
        if(action>=10000&&action-10000<history.size())LoadAddress(history[action-10000]);
        else if(action==EM_SETSEL)SendMessageW(h,EM_SETSEL,0,-1);
        else if(action)SendMessageW(h,action,0,0);
        return 0;
    }
    if(message==WM_GETDLGCODE){auto result=DefSubclassProc(h,message,wp,lp);auto key=reinterpret_cast<MSG*>(lp);return key&&key->wParam==VK_RETURN?result|DLGC_WANTMESSAGE:result;}
    if(message==WM_KEYDOWN&&wp==VK_RETURN){
        auto context=ImmGetContext(h);bool composing=context&&ImmGetCompositionStringW(context,GCS_COMPSTR,nullptr,0)>0;
        if(context)ImmReleaseContext(h,context);
        if(!composing){if(!(lp&(1LL<<30))&&IsWindowEnabled(h))LoadAddress(Text(h));return 0;}
    }
    if(message==WM_CHAR&&wp==VK_RETURN)return 0;
    if(message==WM_NCDESTROY)RemoveWindowSubclass(h,AddressEditProc,id);
    return DefSubclassProc(h,message,wp,lp);
}
HMENU BuildViewMenu(){
    auto menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING|(app.hideFileNames?MF_CHECKED:0),16,app.hideFileNames?L"表示切替：B":L"表示切替：A");
    AppendMenuW(menu,MF_STRING|(app.autoThumbnails?MF_CHECKED:0),9,L"サムネイルサイズ自動化");
    AppendMenuW(menu,MF_STRING|(app.showBackupImages?MF_CHECKED:0),100,L"AB_を含む画像を表示");
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    const wchar_t* labels[]{L"サイドビュー：右",L"サイドビュー：左",L"サイドビュー：下",L"サイドビュー：なし"};
    int selected=app.layout==L"left"?1:app.layout==L"bottom"?2:app.layout==L"none"?3:0;
    for(int i=0;i<4;++i)AppendMenuW(menu,MF_STRING|(i==selected?MF_CHECKED:0),200+i,labels[i]);
    return menu;
}
void ShowViewMenu(){
    auto menu=BuildViewMenu();
    RECT r{};GetWindowRect(AppControl(ViewMenu),&r);
    auto action=TrackUiMenu(menu,TPM_RETURNCMD,r.left,r.bottom,app.window,nullptr);DestroyMenu(menu);
    RunViewAction(action);
}
void RunViewAction(UINT action){
    if(action==100)ToggleBackupImages();
    else if(action>=200&&action<204){SendMessageW(app.placement,CB_SETCURSEL,action-200,0);SendMessageW(app.window,WM_COMMAND,MAKEWPARAM(Placement,CBN_SELCHANGE),reinterpret_cast<LPARAM>(app.placement));}
    else RunOptionAction(action);
    Layout();
}
void ShowCategoryMenu(){
    auto menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING|(!app.categoryMode?MF_CHECKED:0),1,L"分類なし");
    const wchar_t* labels[]{L"タグ別",L"人物別",L"ワールド別",L"グループ別",L"撮影者別"};
    const int modes[]{1,2,4,5,6};
    for(int i=0;i<5;++i)AppendMenuW(menu,MF_STRING|(!app.mdbEnabled?MF_GRAYED:0)|(app.categoryMode==modes[i]?MF_CHECKED:0),20+modes[i],labels[i]);
    RECT r{};GetWindowRect(AppControl(CategoryMenu),&r);
    auto action=TrackUiMenu(menu,TPM_RETURNCMD,r.left,r.bottom,app.window,nullptr);DestroyMenu(menu);
    if(action==1)RequestSort(app.sortMode);else if(action>=21&&action<=26)RequestCategory(action-20);
    Layout();
}
int BrowserLayoutTest(){
    auto directory=AppDirectory()/L"self-test-data";fs::create_directories(directory);
    std::ofstream report(directory/L"v070-ui-result.txt");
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
