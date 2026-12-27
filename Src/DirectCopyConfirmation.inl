namespace directCopy {
constexpr int HoldButton=110, SkipButton=111, RenameButton=112;
constexpr UINT_PTR HoldTimer=1;
constexpr ULONGLONG HoldDuration=1000;
constexpr int Segments=12;
struct Confirmation {
    size_t collisions;
    HWND button=nullptr;
    bool night=false;
    UINT input=0;
    ULONGLONG started=0;
    int lit=0;
};
void ResetHold(Confirmation& state){
    if(!state.input)return;
    state.input=0;
    state.lit=0;
    KillTimer(state.button,HoldTimer);
    if(GetCapture()==state.button)ReleaseCapture();
    InvalidateRect(state.button,nullptr,FALSE);
}
bool InsideHold(HWND button,POINT point){
    RECT bounds{};
    GetClientRect(button,&bounds);
    return PtInRect(&bounds,point)!=FALSE;
}
LRESULT CALLBACK HoldProc(HWND button,UINT message,WPARAM wp,LPARAM lp,UINT_PTR, DWORD_PTR data){
    auto& state=*reinterpret_cast<Confirmation*>(data);
    if(message==WM_GETDLGCODE&&lp){
        const auto& key=*reinterpret_cast<const MSG*>(lp);
        if((key.message==WM_KEYDOWN||key.message==WM_KEYUP)&&(key.wParam==VK_SPACE||key.wParam==VK_RETURN))
            return DLGC_WANTMESSAGE;
    }
    auto start=[&](UINT input){
        if(state.input||GetFocus()!=button)return;
        if(!SetTimer(button,HoldTimer,25,nullptr))return;
        state.input=input;
        state.started=GetTickCount64();
        InvalidateRect(button,nullptr,FALSE);
    };
    switch(message){
    case BM_CLICK: return 0;
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN:
        if(!InsideHold(button,{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}))return 0;
        SetFocus(button);
        start(VK_LBUTTON);
        if(state.input==VK_LBUTTON){
            SetCapture(button);
            if(GetCapture()!=button)ResetHold(state);
        }
        return 0;
    case WM_MOUSEMOVE:
        if(state.input==VK_LBUTTON&&!InsideHold(button,{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}))ResetHold(state);
        break;
    case WM_LBUTTONUP:
        if(state.input==VK_LBUTTON)ResetHold(state);
        return 0;
    case WM_KEYDOWN:
        if(wp==VK_SPACE||wp==VK_RETURN){
            if(!(lp&(1L<<30)))start(UINT(wp));
            return 0;
        }
        break;
    case WM_KEYUP:
        if(wp==VK_SPACE||wp==VK_RETURN){
            if(state.input==wp)ResetHold(state);
            return 0;
        }
        break;
    case WM_CHAR:
        if(wp==L' '||wp==L'\r')return 0;
        break;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
    case WM_KILLFOCUS:
        ResetHold(state);
        break;
    case WM_TIMER:
        if(wp==HoldTimer&&state.input){
            POINT cursor{};
            const bool mouse=state.input==VK_LBUTTON;
            if(GetFocus()!=button||(mouse&&(GetCapture()!=button||!GetCursorPos(&cursor)||
                !ScreenToClient(button,&cursor)||!InsideHold(button,cursor)))){
                ResetHold(state);
                return 0;
            }
            const auto elapsed=GetTickCount64()-state.started;
            if(elapsed>=HoldDuration){
                ResetHold(state);
                EndDialog(GetParent(button),INT_PTR(Choice::Replace));
                return 0;
            }
            const int lit=int(elapsed*Segments/HoldDuration);
            if(lit!=state.lit){
                state.lit=lit;
                InvalidateRect(button,nullptr,FALSE);
            }
            return 0;
        }
        break;
    }
    return DefSubclassProc(button,message,wp,lp);
}
void DrawHold(const DRAWITEMSTRUCT& draw,const Confirmation& state){
    auto dc=draw.hDC;auto bounds=draw.rcItem;
    FillRect(dc,&bounds,ThemeBrush());
    FrameRect(dc,&bounds,GetSysColorBrush(COLOR_GRAYTEXT));
    const int height=bounds.bottom-bounds.top;
    const int radius=std::max(4,height/4),cx=bounds.left+height/2,cy=bounds.top+height/2;
    auto inactive=CreatePen(PS_SOLID,std::max(2,height/14),state.night?RGB(132,143,158):RGB(122,139,158));
    auto active=CreatePen(PS_SOLID,std::max(2,height/14),state.night?RGB(114,178,255):RGB(0,96,186));
    const int saved=SaveDC(dc);
    for(int i=0;i<Segments;++i){
        SelectObject(dc,i<state.lit?active:inactive);
        const double a=(i-3.)*6.283185307/Segments,b=a+0.34;
        MoveToEx(dc,cx+int(std::lround(radius*std::cos(a))),cy+int(std::lround(radius*std::sin(a))),nullptr);
        LineTo(dc,cx+int(std::lround(radius*std::cos(b))),cy+int(std::lround(radius*std::sin(b))));
    }
    auto text=bounds;text.left+=height;text.right-=5;
    SelectObject(dc,reinterpret_cast<HGDIOBJ>(SendMessageW(state.button,WM_GETFONT,0,0)));
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,ThemeForeground());
    DrawTextW(dc,L"長押しで上書きコピー",-1,&text,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    if(draw.itemState&ODS_FOCUS){InflateRect(&bounds,-3,-3);DrawFocusRect(dc,&bounds);}
    RestoreDC(dc,saved);
    DeleteObject(active);DeleteObject(inactive);
}
INT_PTR CALLBACK ConfirmProc(HWND h,UINT message,WPARAM wp,LPARAM lp){
    auto state=reinterpret_cast<Confirmation*>(GetWindowLongPtrW(h,DWLP_USER));
    if(message==WM_INITDIALOG){
        state=reinterpret_cast<Confirmation*>(lp);
        SetWindowLongPtrW(h,DWLP_USER,lp);
        RECT bounds{0,0,614,151};
        AdjustWindowRectEx(&bounds,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(h,GWL_EXSTYLE)));
        SetWindowPos(h,nullptr,0,0,bounds.right-bounds.left,bounds.bottom-bounds.top,SWP_NOMOVE|SWP_NOZORDER);
        SetWindowTextW(h,L"コピー先の同名ファイル");
        auto add=[&](const wchar_t* type,const wchar_t* label,DWORD style,int x,int y,int w,int height,int id){
            auto child=CreateWindowExW(0,type,label,WS_CHILD|WS_VISIBLE|style,x,y,w,height,h,
                reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
            SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),FALSE);
            return child;
        };
        auto text=L"コピー先と同名の画像が "+std::to_wstring(state->collisions)+
            L" 枚あります。以下の操作を同名の画像すべてに適用します。\r\n上書きする場合は、ボタンを1秒間押し続けてください。";
        add(L"STATIC",text.c_str(),SS_LEFT,12,12,590,72,105);
        state->button=add(L"BUTTON",L"長押しで上書きコピー",BS_OWNERDRAW|WS_TABSTOP,12,96,230,42,HoldButton);
        add(L"BUTTON",L"スキップ",WS_TABSTOP,250,96,112,42,SkipButton);
        add(L"BUTTON",L"連番で別名保存",WS_TABSTOP,370,96,116,42,RenameButton);
        auto cancel=add(L"BUTTON",L"キャンセル",WS_TABSTOP|BS_DEFPUSHBUTTON,494,96,108,42,IDCANCEL);
        if(!state->button||!SetWindowSubclass(state->button,HoldProc,1,reinterpret_cast<DWORD_PTR>(state))){
            EndDialog(h,-1);
            return TRUE;
        }
        ScaleUiDialog(h);
        SendMessageW(h,DM_SETDEFID,IDCANCEL,0);
        SetFocus(cancel);
        return FALSE;
    }
    if(state){
        if(message==WM_DRAWITEM&&wp==HoldButton){DrawHold(*reinterpret_cast<DRAWITEMSTRUCT*>(lp),*state);return TRUE;}
        if(message==WM_ACTIVATE&&LOWORD(wp)==WA_INACTIVE)ResetHold(*state);
        if(message==WM_CLOSE||(message==WM_COMMAND&&LOWORD(wp)==IDCANCEL)){
            ResetHold(*state);EndDialog(h,INT_PTR(Choice::Cancel));return TRUE;
        }
        if(message==WM_COMMAND&&HIWORD(wp)==BN_CLICKED){
            if(LOWORD(wp)==SkipButton||LOWORD(wp)==RenameButton){
                ResetHold(*state);
                EndDialog(h,INT_PTR(LOWORD(wp)==SkipButton?Choice::Skip:Choice::Rename));return TRUE;
            }
        }
    }
    if(message==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);FillRect(reinterpret_cast<HDC>(wp),&r,ThemeBrush());return TRUE;}
    if(message==WM_NOTIFY&&reinterpret_cast<NMHDR*>(lp)->code==NM_CUSTOMDRAW){
        SetWindowLongPtrW(h,DWLP_MSGRESULT,ThemeNotify(reinterpret_cast<NMHDR*>(lp)));return TRUE;
    }
    if(message==WM_CTLCOLORSTATIC||message==WM_CTLCOLORBTN)return ThemeControlColor(reinterpret_cast<HDC>(wp),reinterpret_cast<HWND>(lp));
    return FALSE;
}
Choice Confirm(size_t collisions){
    Confirmation state{collisions};
    const auto color=ThemeForeground();
    state.night=GetRValue(color)+GetGValue(color)+GetBValue(color)>384;
    struct Template{DLGTEMPLATE dialog;WORD menu,cls,title;};
    alignas(DWORD) Template ui{{WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER,0,0,0,0,325,115},0,0,0};
    auto result=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&ui.dialog,app.window,ConfirmProc,reinterpret_cast<LPARAM>(&state));
    if(result==-1)throw std::runtime_error("同名ファイルの確認画面を開けませんでした。");
    return static_cast<Choice>(result);
}
}
