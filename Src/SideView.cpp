#include "ViewerRuntime.h"
#include "SelfUpdate.h"
#include <windowsx.h>
#include "Observation.inl"
namespace {
constexpr UINT TabBase=2600;
int observationWheel=0;
constexpr UINT_PTR SideLayoutTimer=62;
ULONGLONG sideLayoutAt=0;
bool Observing(){return app.metadataTabs&&TabCtrl_GetCurSel(app.metadataTabs)==(app.mdbEnabled?4:3);}
void ScrollSide(int next){app.sideScroll=std::clamp(next,0,std::max(0,app.sideContent));LayoutSideView();}
void PaintVerticalTab(DRAWITEMSTRUCT* draw){
    int selected=TabCtrl_GetCurSel(app.metadataTabs),index=int(draw->CtlID)-TabBase;
    auto r=draw->rcItem;auto brush=CreateSolidBrush(ThemeBackground());
    if(UsesBackdrop(draw->hwndItem))PaintBackdrop(draw->hwndItem,draw->hDC,r);else FillRect(draw->hDC,&r,brush);DeleteObject(brush);auto border=CreateSolidBrush(ThemeForeground());FrameRect(draw->hDC,&r,border);if(index==selected){auto inner=r;InflateRect(&inner,-2,-2);FrameRect(draw->hDC,&inner,border);}DeleteObject(border);
    int saved=SaveDC(draw->hDC);SelectObject(draw->hDC,UiFont());SetBkMode(draw->hDC,TRANSPARENT);SetTextColor(draw->hDC,UsesBackdrop(draw->hwndItem)?ThemeForeground():index==selected?GetSysColor(COLOR_BTNTEXT):ThemeForeground());
    SetTextColor(draw->hDC,ThemeForeground());auto text=Text(draw->hwndItem);DrawTextW(draw->hDC,text.c_str(),-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);if(draw->itemState&ODS_FOCUS){InflateRect(&r,-3,-3);DrawFocusRect(draw->hDC,&r);}RestoreDC(draw->hDC,saved);
}
LRESULT CALLBACK SideProc(HWND h,UINT m,WPARAM wp,LPARAM lp){
    if(m==WM_TIMER&&wp==ObservationFormatTimer){UpdateObservationWrap(true);return 0;}
    if(m==WM_TIMER&&wp==SideLayoutTimer){KillTimer(h,SideLayoutTimer);LayoutSideView(true);return 0;}
    if(m==WM_SIZE){if(!UiRepaintActive())LayoutSideView();return 0;}
    if(m==WM_MOUSEWHEEL){if(Observing())return 0;app.sideWheel+=GET_WHEEL_DELTA_WPARAM(wp);int delta=app.sideWheel/WHEEL_DELTA;app.sideWheel%=WHEEL_DELTA;ScrollSide(app.sideScroll-delta*std::max(36,UiLineHeight()*3));return 0;}
    if(m==WM_VSCROLL){SCROLLINFO info{sizeof(info),SIF_ALL};GetScrollInfo(h,SB_VERT,&info);int next=app.sideScroll;switch(LOWORD(wp)){case SB_TOP:next=0;break;case SB_BOTTOM:next=app.sideContent;break;case SB_LINEUP:next-=UiLineHeight()+4;break;case SB_LINEDOWN:next+=UiLineHeight()+4;break;case SB_PAGEUP:next-=int(info.nPage);break;case SB_PAGEDOWN:next+=int(info.nPage);break;case SB_THUMBTRACK:case SB_THUMBPOSITION:next=info.nTrackPos;break;}ScrollSide(next);return 0;}
    if(m==WM_APP+16){EnsureSideVisible(GetFocus());return 0;}
    if(m==WM_COMMAND&&ObservationCommand(wp))return 0;
    if(m==WM_COMMAND&&LOWORD(wp)==2690&&HIWORD(wp)==CBN_SELCHANGE){TabCtrl_SetCurSel(app.metadataTabs,int(SendMessageW(app.sideSelector,CB_GETCURSEL,0,0)));LayoutSideView();return 0;}
    if(m==WM_COMMAND&&LOWORD(wp)>=TabBase&&LOWORD(wp)<TabBase+5&&HIWORD(wp)==BN_CLICKED){int index=LOWORD(wp)-TabBase;if(index<TabCtrl_GetItemCount(app.metadataTabs)){TabCtrl_SetCurSel(app.metadataTabs,index);LayoutSideView();}return 0;}
    if(m==WM_DRAWITEM){auto d=reinterpret_cast<DRAWITEMSTRUCT*>(lp);if(d->CtlID>=TabBase&&d->CtlID<TabBase+TabCtrl_GetItemCount(app.metadataTabs)){PaintVerticalTab(d);return TRUE;}}
    if(m==WM_COMMAND||m==WM_NOTIFY||m==WM_DRAWITEM||m==WM_MEASUREITEM)return SendMessageW(app.window,m,wp,lp);
    if(m==WM_CTLCOLORSTATIC||m==WM_CTLCOLOREDIT||m==WM_CTLCOLORLISTBOX||m==WM_CTLCOLORBTN)return ThemeControlColor(reinterpret_cast<HDC>(wp),reinterpret_cast<HWND>(lp));
    if(m==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);PaintBackdrop(h,reinterpret_cast<HDC>(wp),r);return 1;}
    return DefWindowProcW(h,m,wp,lp);
}
int ImageHeight(int width){
    auto frame=OcrTestSource()?OcrTestPreview():stage3::RecordingOcr()?person_ocr::Preview():std::shared_ptr<const Pixels>{};
    auto& p=frame?*frame:app.previewPixels;
    return p.width&&p.height?int(std::clamp(double(width)*p.height/p.width,1.0,double(INT_MAX/4))):std::max(60,width*9/16);
}
}
HWND AppControl(int id){auto h=GetDlgItem(app.window,id);if(!h)h=GetDlgItem(app.shellPane,id);return h?h:GetDlgItem(app.side,id);}
HWND SideHit(POINT point){MapWindowPoints(app.window,app.side,&point,1);return ChildWindowFromPointEx(app.side,point,CWP_SKIPINVISIBLE);}
void CreateSideView(){
    WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"KuniSideView";wc.lpfnWndProc=SideProc;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);
    app.side=CreateWindowExW(WS_EX_CONTROLPARENT,wc.lpszClassName,L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,0,0,1,1,app.window,nullptr,wc.hInstance,nullptr);
    app.sideSelector=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP|WS_VSCROLL,0,0,1,200,app.side,reinterpret_cast<HMENU>(2690),wc.hInstance,nullptr);SendMessageW(app.sideSelector,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),FALSE);
    for(int i=0;i<5;++i){app.verticalTabs[i]=CreateWindowExW(0,L"BUTTON",L"",WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,0,0,1,1,app.side,reinterpret_cast<HMENU>(INT_PTR(TabBase+i)),wc.hInstance,nullptr);SendMessageW(app.verticalTabs[i],WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),FALSE);}
}
void ResetSideScroll(){app.sideScroll=app.sideWheel=observationWheel=0;}
bool SideWheel(HWND hovered,WPARAM wp,LPARAM lp){
    if(!app.side||!(hovered==app.side||IsChild(app.side,hovered)))return false;
    // Let open dropdown lists consume their own wheel instead of moving the pane.
    wchar_t type[64]{};GetClassNameW(hovered,type,64);if(wcscmp(type,L"ComboLBox")==0||(wcscmp(type,L"ComboBox")==0&&SendMessageW(hovered,CB_GETDROPPEDSTATE,0,0)==TRUE))return false;
    if(Observing()){if(hovered==observationText||IsChild(observationText,hovered)){observationWheel+=GET_WHEEL_DELTA_WPARAM(wp);int delta=observationWheel/WHEEL_DELTA;observationWheel%=WHEEL_DELTA;if(delta){UINT lines=3;SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);if(lines==WHEEL_PAGESCROLL){for(int i=0;i<std::abs(delta);++i)SendMessageW(observationText,WM_VSCROLL,delta>0?SB_PAGEUP:SB_PAGEDOWN,0);}else SendMessageW(observationText,EM_LINESCROLL,0,-LONGLONG(delta)*std::min(lines,UINT(INT_MAX)));}}return true;}
    SendMessageW(app.side,WM_MOUSEWHEEL,wp,lp);return true;
}
void EnsureSideVisible(HWND h){
    if(!h||!app.side||Observing()||!IsChild(app.side,h))return;RECT child{},view{};GetWindowRect(h,&child);GetWindowRect(app.side,&view);
    int delta=child.top<view.top?child.top-view.top:child.bottom>view.bottom?std::min(child.top-view.top,child.bottom-view.bottom):0;if(delta)ScrollSide(app.sideScroll+delta);
}
bool SidePreviewEnabled(){return app.layout!=L"none"&&!app.shellCollapsed&&app.shellCategory==4&&app.metadataTabs&&TabCtrl_GetCurSel(app.metadataTabs)<2;}
void LayoutSideView(bool final){
    if(!app.side||!app.preview||!app.metadataTabs||!app.simple||!app.details||app.sideLayout)return;
    if(app.shellPane&&(app.shellCategory!=4||app.shellCollapsed||app.layout==L"none")){KillTimer(app.side,SideLayoutTimer);KillTimer(app.side,ObservationFormatTimer);return;}
    if(!final&&(app.draggingSplitter||app.sizingWindow)&&GetTickCount64()-sideLayoutAt<33){SetTimer(app.side,SideLayoutTimer,33,nullptr);return;}
    KillTimer(app.side,SideLayoutTimer);sideLayoutAt=GetTickCount64();
    UiRepaintBatch paintBatch(app.side);app.sideLayout=true;
    RECT viewport{};GetClientRect(app.side,&viewport);int w=std::max(1L,viewport.right),h=std::max(1L,viewport.bottom);bool bottom=app.layout==L"bottom",none=app.layout==L"none";
    // Only the log scrolls in Observation. Other tabs keep a stable outer gutter.
    bool observation=Observing();if(observation)ResetSideScroll();
    ShowScrollBar(app.side,SB_VERT,!observation);GetClientRect(app.side,&viewport);w=std::max(1L,viewport.right);h=std::max(1L,viewport.bottom);
    int index=TabCtrl_GetCurSel(app.metadataTabs);if(index<0)index=0;
    bool preview=index<2&&!none;
    static bool previousPreview=true;if(previousPreview!=preview){app.sideScroll=0;previousPreview=preview;if(!preview){KillTimer(app.preview,1);app.previewPixels={};app.previewDedicated=false;app.previewOriginalRequested=false;++app.previewRevision;}else if(app.selected>=0&&app.selected<int(app.files.size())&&!IsFolderItem(app.selected)){Job job{JobKind::Preview,app.generation,app.selection,app.selected,app.files[app.selected],L""};job.width=1024;try{job.sourceKey=ThumbnailCache::Key(job.path);app.previewSourceKey=job.sourceKey;Queue(std::move(job),true);}catch(...){}}}
    int imageW=bottom?std::max(1,w/3):w,imageH=ImageHeight(imageW),gap=4;
    if(bottom){int remaining=std::max(UiScale(210),UiTextWidth(L"シンプル")+UiScale(130));int maxWidth=std::max(1,w-std::min(w-1,remaining)-gap);double ratio=double(ImageHeight(1024))/1024;imageW=std::clamp(int(h/std::max(.001,ratio)),1,maxWidth);imageH=std::min(h,ImageHeight(imageW));}
    if(!preview){imageW=0;imageH=0;}
    int tabX=bottom&&preview?imageW+gap:0,tabY=bottom||!preview?0:imageH+gap,tabW=std::max(1,w-tabX),line=UiLineHeight();
    int header=std::max(24,line+8),nav=bottom?std::min(std::max(60,tabW/2),std::max(88,UiTextWidth(L"シンプル")+12)):0;
    int required=0;
    for(int i=0;i<TabCtrl_GetItemCount(app.metadataTabs);++i){wchar_t label[64]{};TCITEMW item{};item.mask=TCIF_TEXT;item.pszText=label;item.cchTextMax=64;TabCtrl_GetItem(app.metadataTabs,i,&item);required+=UiTextWidth(label)+24;}
    bool dropdown=tabW<required||(observation&&bottom&&h<TabCtrl_GetItemCount(app.metadataTabs)*(header+2));
    bool vertical=bottom&&!dropdown;
    if(dropdown)nav=0;
    RECT page{tabX+(vertical?nav+gap:4),tabY+(vertical?0:header),w-4,0};
    int pageW=std::max(1L,page.right-page.left);
    // Line wrapping needs the width only. Never move the measuring pane over the image.
    static int measuredWidth=0;static HFONT measuredFont=nullptr;
    if(index==0&&!none&&(app.simpleLayoutDirty||measuredWidth!=pageW||measuredFont!=UiFont())){
        RECT current{};GetClientRect(app.simple,&current);
        app.sideMeasuring=true;app.simpleScroll=0;SetWindowPos(app.simple,nullptr,0,0,pageW,std::max(1L,current.bottom),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW);LayoutSimple();app.sideMeasuring=false;
        measuredWidth=pageW;measuredFont=UiFont();
    }
    int editHeader=UiControlHeight()+std::max(32,line*2+4)+4,editX=0;
    if(index==1)for(auto control:{app.editButton,app.saveButton,app.cancelButton}){int bw=std::min(pageW,std::max(control==app.cancelButton?88:64,UiTextWidth(Text(control))+16));if(editX&&editX+bw>pageW){editX=0;editHeader+=UiControlHeight()+4;}editX+=bw+4;}
    int body=index==0?std::max(40,app.simpleContentHeight):index==1?(app.editing?app.editorUi.DesiredHeight()+editHeader:std::max(240,h-header)):std::max(1,h-(vertical?0:header));
    int tabH=(vertical?0:header)+body,total=std::max(imageH,tabY+tabH);
    if(vertical)total=std::max(total,int(TabCtrl_GetItemCount(app.metadataTabs))*(header+2));
    if(observation){app.sideContent=0;}else{SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS|SIF_DISABLENOSCROLL};info.nMax=std::max(0,total-1);info.nPage=h;info.nPos=app.sideScroll;SetScrollInfo(app.side,SB_VERT,&info,TRUE);info.fMask=SIF_POS;GetScrollInfo(app.side,SB_VERT,&info);app.sideScroll=info.nPos;app.sideContent=std::max(0,total-h);}
    int yoff=app.sideScroll;MoveWindow(app.preview,0,-yoff,imageW,imageH,FALSE);ShowWindow(app.preview,preview?SW_SHOW:SW_HIDE);
    MoveWindow(app.metadataTabs,tabX,tabY-yoff,tabW,tabH,FALSE);ShowWindow(app.metadataTabs,!bottom&&!dropdown&&!none?SW_SHOW:SW_HIDE);
    for(int i=0;i<5;++i){auto button=app.verticalTabs[i];bool show=vertical&&!none&&i<TabCtrl_GetItemCount(app.metadataTabs);ShowWindow(button,show?SW_SHOW:SW_HIDE);if(show){wchar_t text[64]{};TCITEMW item{};item.mask=TCIF_TEXT;item.pszText=text;item.cchTextMax=64;TabCtrl_GetItem(app.metadataTabs,i,&item);SetWindowTextW(button,text);MoveWindow(button,tabX,i*(header+2)-yoff,nav,header,FALSE);InvalidateRect(button,nullptr,FALSE);}}
    static std::vector<std::wstring> selectorLabels;std::vector<std::wstring> labels;
    for(int i=0;i<TabCtrl_GetItemCount(app.metadataTabs);++i){wchar_t label[64]{};TCITEMW item{};item.mask=TCIF_TEXT;item.pszText=label;item.cchTextMax=64;TabCtrl_GetItem(app.metadataTabs,i,&item);labels.emplace_back(label);}
    if(labels!=selectorLabels||SendMessageW(app.sideSelector,CB_GETCOUNT,0,0)!=int(labels.size())){SendMessageW(app.sideSelector,CB_RESETCONTENT,0,0);for(auto& label:labels)SendMessageW(app.sideSelector,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));selectorLabels=std::move(labels);}
    SendMessageW(app.sideSelector,CB_SETCURSEL,index,0);
    MoveWindow(app.sideSelector,tabX,tabY-yoff,tabW,header+180,FALSE);ShowWindow(app.sideSelector,dropdown&&!none?SW_SHOW:SW_HIDE);
    page.top-=yoff;page.bottom=page.top+body;
    ShowWindow(app.simple,index==0&&!none?SW_SHOW:SW_HIDE);if(index==0&&!none){MoveWindow(app.simple,page.left,page.top,pageW,body,FALSE);LayoutSimple();}
    bool detailed=index==1&&!none;int buttonH=UiControlHeight(),statusH=std::max(32,line*2+4),bx=0,by=page.top;
    if(detailed)for(auto control:{app.editButton,app.saveButton,app.cancelButton}){int bw=std::min(pageW,std::max(control==app.cancelButton?88:64,UiTextWidth(Text(control))+16));if(bx&&bx+bw>pageW){bx=0;by+=buttonH+4;}MoveWindow(control,page.left+bx,by,bw,buttonH,FALSE);bx+=bw+4;}
    int editTop=by+buttonH+statusH+4;if(detailed)MoveWindow(app.editStatus,page.left,by+buttonH+2,pageW,statusH,FALSE);
    if(detailed&&!app.editing)MoveWindow(app.details,page.left,editTop,pageW,std::max(1L,page.bottom-editTop),FALSE);
    for(auto control:{app.editButton,app.saveButton,app.cancelButton,app.editStatus})ShowWindow(control,detailed?SW_SHOW:SW_HIDE);
    app.editorUi.Place(page.left,editTop,pageW,std::max(1L,page.bottom-editTop),detailed&&app.editing);ShowWindow(app.details,detailed&&!app.editing?SW_SHOW:SW_HIDE);
    LayoutOcrUi(page,index==2&&!none);LayoutMdbApplyUi(page,index==3&&app.mdbEnabled&&!none);LayoutObservation(page,index==(app.mdbEnabled?4:3)&&!none);
    for(auto control:{app.simple,app.details,app.editorUi.Window(),app.editButton,app.saveButton,app.cancelButton,app.editStatus})SetWindowPos(control,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    app.sideLayout=false;
}

#ifdef KUNI_ENABLE_TESTS
#include "Tests/SideRedrawTests.inl"
#endif
