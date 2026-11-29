#include "ViewerRuntime.h"
#include "SevenZip.h"
#include <richedit.h>
void CaptureV0412Ui(const fs::path&,HWND);
namespace {
LRESULT CALLBACK CountFontScrollPaint(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data){if(m==WM_PAINT)++*reinterpret_cast<int*>(data);return DefSubclassProc(h,m,wp,lp);}
struct Surface {
    HDC dc=CreateCompatibleDC(nullptr);HBITMAP bitmap=nullptr;HGDIOBJ previous=nullptr;
    Surface(){BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=300;info.bmiHeader.biHeight=-50;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* bits=nullptr;bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);previous=SelectObject(dc,bitmap);}
    ~Surface(){SelectObject(dc,previous);DeleteObject(bitmap);DeleteDC(dc);}
};
RECT Box(HWND child,HWND parent){RECT r{};GetWindowRect(child,&r);MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&r),2);return r;}
}
int SideRefreshTest(){
    auto root=AppDirectory();std::ofstream report(root/L"v0616-result.txt");
    auto check=[&](bool ok,const char* text){if(!ok)throw std::runtime_error(text);report<<"PASS: "<<text<<std::endl;};
    auto pump=[](){MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}};
    try{
        KillTimer(app.window,RecordTimer);ShowWindow(app.window,SW_SHOWNOACTIVATE);
        app.layout=L"bottom";app.sideHeight=140;TabCtrl_SetCurSel(app.metadataTabs,0);Layout();
        app.previewDedicated=true;app.previewOriginalRequested=true;app.previewPixels={400,800,std::vector<BYTE>(400*800*4,255)};++app.previewRevision;
        std::vector<int> heights;
        for(int height:{140,220,320}){app.sideHeight=height;Layout();RECT preview{},view{};GetClientRect(app.preview,&preview);GetClientRect(app.side,&view);heights.push_back(preview.bottom);check(preview.bottom<=view.bottom&&std::abs(preview.bottom-preview.right*2)<=1,"bottom portrait follows height without distortion");auto image=Box(app.preview,app.side),tabs=Box(app.verticalTabs[0],app.side);check(image.right<tabs.left,"bottom preview leaves metadata controls separate");}
        check(heights[0]<heights[1]&&heights[1]<heights[2],"bottom preview grows as splitter height increases");
        for(auto shape:{std::pair<UINT,UINT>{800,400},{400,400},{4000,100}}){app.previewPixels={shape.first,shape.second,std::vector<BYTE>(size_t(shape.first)*shape.second*4,255)};++app.previewRevision;LayoutSideView();RECT r{};GetClientRect(app.preview,&r);check(std::abs(double(r.bottom)-double(r.right)*shape.second/shape.first)<=1,"landscape square and panoramic preview preserve aspect");}
        auto text=GetDlgItem(app.side,2702);check(text!=nullptr,"observation Rich Edit exists");
        for(bool mdb:{false,true}){
            app.mdbEnabled=mdb;RefreshMdbApplyUi();int tab=mdb?4:3;TabCtrl_SetCurSel(app.metadataTabs,tab);
            for(auto layout:{L"right",L"left",L"bottom"}){app.layout=layout;app.sideHeight=300;Layout();check(!(GetWindowLongPtrW(app.side,GWL_STYLE)&WS_VSCROLL)&&app.sideScroll==0&&app.sideContent==0,"observation hides outer scrolling in every placement");check((GetWindowLongPtrW(text,GWL_STYLE)&WS_VISIBLE)&&!SidePreviewEnabled(),"observation log uses pane without image preview");
                if(app.layout==L"bottom"){Surface surface;DRAWITEMSTRUCT draw{};draw.CtlType=ODT_BUTTON;draw.CtlID=2600+tab;draw.hwndItem=app.verticalTabs[tab];draw.hDC=surface.dc;draw.rcItem={0,0,120,30};check(SendMessageW(app.side,WM_DRAWITEM,draw.CtlID,reinterpret_cast<LPARAM>(&draw))==TRUE,"last vertical observation tab is drawn including fifth MDB tab");}
                std::wstring lines;for(int i=0;i<180;++i)lines+=L"12:34:56 join Test user &usr_01234567-abcd-1234-abcd-0123456789ab\r\n";SetWindowTextW(text,lines.c_str());SendMessageW(text,EM_SETSEL,0,0);SendMessageW(text,WM_VSCROLL,SB_TOP,0);SetFocus(app.path);
                auto before=SendMessageW(text,EM_GETFIRSTVISIBLELINE,0,0);for(int i=0;i<4;++i)check(SideWheel(text,MAKEWPARAM(0,-WHEEL_DELTA/4),0),"log wheel consumed independently of keyboard focus");
                check(SendMessageW(text,EM_GETFIRSTVISIBLELINE,0,0)>before&&app.sideScroll==0,"small wheel deltas scroll log instead of side pane");
                SendMessageW(text,WM_VSCROLL,SB_BOTTOM,0);SideWheel(text,MAKEWPARAM(0,-WHEEL_DELTA),0);check(app.sideScroll==0,"log end does not scroll outer pane");
                SideWheel(GetDlgItem(app.side,2701),MAKEWPARAM(0,-WHEEL_DELTA),0);check(SendDlgItemMessageW(app.side,2701,CB_GETCURSEL,0,0)==0,"closed observation dropdown is not changed by wheel");
                auto toggle=GetDlgItem(app.side,2703);if(app.observationWrap)SendMessageW(toggle,BM_CLICK,0,0);check((GetWindowLongPtrW(text,GWL_STYLE)&WS_HSCROLL)!=0,"wrap OFF retains horizontal log scrolling");SendMessageW(toggle,BM_CLICK,0,0);
                TabCtrl_SetCurSel(app.metadataTabs,0);LayoutSideView();check((GetWindowLongPtrW(app.side,GWL_STYLE)&WS_VSCROLL)!=0,"other tabs restore outer scrollbar");TabCtrl_SetCurSel(app.metadataTabs,tab);LayoutSideView();
            }
            app.mdbEnabled=!mdb;RefreshMdbApplyUi();LayoutSideView();check(TabCtrl_GetCurSel(app.metadataTabs)==(app.mdbEnabled?4:3),"MDB toggle preserves selected Observation");
        }
        app.layout=L"bottom";app.sideHeight=120;Layout();auto logBox=Box(text,app.side);RECT side{};GetClientRect(app.side,&side);check(logBox.top>=0&&logBox.bottom<=side.bottom,"short bottom observation keeps log inside viewport");
        CaptureV0412Ui(root/L"v0616-observation-bottom.png",app.window);
        app.layout=L"right";Layout();
        auto savedColors=app.observationColors;
        for(bool dark:{false,true}){
            app.darkTheme=dark;ApplyTheme();
            ShowFontDialog([&](HWND h){
                check((GetWindowLongPtrW(h,GWL_STYLE)&WS_THICKFRAME)!=0,"font dialog is resizable");
                Surface surface;DRAWITEMSTRUCT draw{};draw.CtlType=ODT_STATIC;draw.CtlID=2821;draw.hwndItem=GetDlgItem(h,2821);draw.hDC=surface.dc;draw.rcItem={0,0,24,28};
                SetDlgItemTextW(h,2801,L"#123456");SendMessageW(h,WM_DRAWITEM,draw.CtlID,reinterpret_cast<LPARAM>(&draw));check(GetPixel(surface.dc,8,9)==RGB(18,52,86),"live swatch renders edited RGB code exactly in either theme");
                SetDlgItemTextW(h,2801,L"#GG0000");SendMessageW(h,WM_DRAWITEM,draw.CtlID,reinterpret_cast<LPARAM>(&draw));check(GetPixel(surface.dc,8,9)!=RGB(18,52,86),"invalid swatch does not retain old valid color");SendMessageW(h,WM_COMMAND,IDOK,0);check(!Text(GetDlgItem(h,2899)).empty(),"invalid color blocks Apply");
                SetDlgItemTextW(h,2801,L"#123456");CaptureV0412Ui(root/(dark?L"v0616-font-night.png":L"v0616-font-light.png"),h);
                RECT bounds{0,0,480+GetSystemMetrics(SM_CXVSCROLL),320};AdjustWindowRectEx(&bounds,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(h,GWL_EXSTYLE)));SetWindowPos(h,nullptr,0,0,bounds.right-bounds.left,bounds.bottom-bounds.top,SWP_NOMOVE|SWP_NOZORDER);RECT client{};GetClientRect(h,&client);check(client.right>=480&&client.bottom>=320,"font minimum client is 480 by 320");
                auto footer=Box(GetDlgItem(h,IDOK),h);SendMessageW(h,WM_VSCROLL,SB_BOTTOM,0);check(GetScrollPos(h,SB_VERT)>0&&Box(GetDlgItem(h,IDOK),h).top==footer.top,"font content scrolls while footer remains fixed");
                SetFocus(GetDlgItem(h,2819));pump();auto last=Box(GetDlgItem(h,2819),h);check(last.top>=0&&last.bottom<footer.top&&GetFocus()==GetDlgItem(h,2819),"focus brings clipped last color into view");
                SendMessageW(h,WM_NEXTDLGCTL,0,0);pump();check(GetFocus()==GetDlgItem(h,2703),"Tab from last color reaches fixed footer");
                check(Text(GetDlgItem(h,2801))==L"#123456","resize and scroll preserve uncommitted color input");CaptureV0412Ui(root/(dark?L"v0616-font-min-night.png":L"v0616-font-min-light.png"),h);
                SendMessageW(h,WM_COMMAND,2703,0);check(Text(GetDlgItem(h,2801))==FormatObservationRgb(DefaultObservationColors()[0][1]),"Defaults restores color fields");SendMessageW(h,WM_COMMAND,IDCANCEL,0);
            });check(app.observationColors==savedColors,"font Cancel leaves saved colors unchanged");
            SetAppFont(L"",18,false);
            ShowFontDialog([&](HWND h){
                RECT bounds{0,0,480+GetSystemMetrics(SM_CXVSCROLL),320};AdjustWindowRectEx(&bounds,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(h,GWL_EXSTYLE)));SetWindowPos(h,nullptr,0,0,bounds.right-bounds.left,bounds.bottom-bounds.top,SWP_NOMOVE|SWP_NOZORDER);
                SetFocus(GetDlgItem(h,IDCANCEL));SendMessageW(h,WM_VSCROLL,SB_TOP,0);int paints=0;auto edit=GetDlgItem(h,2800);SetWindowSubclass(edit,CountFontScrollPaint,6170,reinterpret_cast<DWORD_PTR>(&paints));
                for(int direction:{SB_LINEDOWN,SB_LINEUP})for(int step=0;step<6;++step){SendMessageW(h,WM_VSCROLL,direction,0);pump();Sleep(40);}
                check(paints>2,"18pt minimum slow scrolling repaints native color edits at intermediate positions");check(!GetUpdateRect(edit,nullptr,FALSE),"visible edit repaint is completed after scroll layout");
                CaptureV0412Ui(root/(dark?L"v0617-font-scroll-18-night.png":L"v0617-font-scroll-18-light.png"),h);RemoveWindowSubclass(edit,CountFontScrollPaint,6170);SendMessageW(h,WM_COMMAND,IDCANCEL,0);
            });SetAppFont(L"",10,false);
            std::exception_ptr exportError;ShowExportSettings([&](HWND h){try{
                CheckDlgButton(h,2910,BST_CHECKED);SendMessageW(h,WM_COMMAND,2910,0);CheckDlgButton(h,2916,BST_CHECKED);SendMessageW(h,WM_COMMAND,2916,0);
                check(IsDlgButtonChecked(h,2910)==BST_CHECKED&&IsDlgButtonChecked(h,2916)==BST_CHECKED&&IsWindowEnabled(GetDlgItem(h,2914))&&IsWindowEnabled(GetDlgItem(h,2919)),"export checkbox states and dependent controls retained");
                if(dark){Surface surface;NMCUSTOMDRAW draw{};draw.hdr.hwndFrom=GetDlgItem(h,2910);draw.hdr.code=NM_CUSTOMDRAW;draw.dwDrawStage=CDDS_PREPAINT;draw.hdc=surface.dc;draw.rc={0,0,280,32};check(ThemeNotify(&draw.hdr)==CDRF_SKIPDEFAULT,"night checkbox uses type-aware custom draw");check(GetPixel(surface.dc,5,12)!=ThemeBackground(),"night checkbox preserves visible check box");}
                RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);CaptureV0412Ui(root/(dark?L"v0616-export-night.png":L"v0616-export-light.png"),h);
                SendDlgItemMessageW(h,2914,CB_SHOWDROPDOWN,TRUE,0);COMBOBOXINFO info{sizeof(info)};GetComboBoxInfo(GetDlgItem(h,2914),&info);CaptureV0412Ui(root/(dark?L"v0616-export-list-night.png":L"v0616-export-list-light.png"),info.hwndList);SendDlgItemMessageW(h,2914,CB_SHOWDROPDOWN,FALSE,0);
                SendMessageW(h,WM_COMMAND,IDCANCEL,0);
            }catch(...){exportError=std::current_exception();EndDialog(h,IDCANCEL);}});if(exportError)std::rethrow_exception(exportError);
            for(int id:{HistoryBack,HistoryForward})EnableWindow(AppControl(id),TRUE);CaptureV0412Ui(root/(dark?L"v0616-navigation-night.png":L"v0616-navigation-light.png"),app.window);for(int id:{HistoryBack,HistoryForward})EnableWindow(AppControl(id),FALSE);
        }
        app.darkTheme=false;ApplyTheme();report<<"ALL PASSED\n";return 0;
    }catch(const winrt::hresult_error& e){report<<"FAIL HRESULT: "<<std::hex<<static_cast<unsigned>(e.code())<<std::endl;return 1;}
    catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;return 1;}
}
