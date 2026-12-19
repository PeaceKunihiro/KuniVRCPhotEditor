#pragma once
#include <windowsx.h>
// Shared presentation rules; callers keep their own data and cache resolution.
inline std::wstring ImageGridLabel(HDC dc,std::wstring text,int width,bool hideNames){
    auto fits=[&](const std::wstring& value){SIZE size{};GetTextExtentPoint32W(dc,value.c_str(),int(value.size()),&size);return size.cx<=width;};
    if(!hideNames&&!fits(text)){while(!text.empty()&&!fits(text+L"…")){text.pop_back();if(!text.empty()&&text.back()>=0xD800&&text.back()<=0xDBFF)text.pop_back();}text+=L"…";}return text;
}
inline void DrawImageGridCaption(HDC dc,HWND list,int index){
    RECT label{},icon{};
    if(!ListView_GetItemRect(list,index,&label,LVIR_LABEL)||!ListView_GetItemRect(list,index,&icon,LVIR_ICON))return;
    label.left=icon.left;label.right=icon.right;
    int saved=SaveDC(dc);
    // Restore the underlying surface to erase native highlighting and old text.
    if(UsesBackdrop(list))PaintBackdrop(list,dc,label);
    else{
        SetDCBrushColor(dc,ThemeListBackground(list));
        FillRect(dc,&label,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    if(ListView_GetItemState(list,index,LVIS_SELECTED)&LVIS_SELECTED)FillRect(dc,&label,ThemeSelectionBrush());
    auto font=reinterpret_cast<HFONT>(SendMessageW(list,WM_GETFONT,0,0));
    SelectObject(dc,font?font:UiFont());
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,ThemeForeground());
    wchar_t name[2048]{};
    ListView_GetItemText(list,index,0,name,ARRAYSIZE(name));
    DrawTextW(dc,name,-1,&label,DT_CENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    RestoreDC(dc,saved);
}
inline void DrawImageGridSelection(HDC dc,HWND list,int index,bool){
    RECT rect{};
    if(!ListView_GetItemRect(list,index,&rect,LVIR_ICON))return;
    int saved=SaveDC(dc);
    InflateRect(&rect,-1,-1);
    auto state=ListView_GetItemState(list,index,LVIS_SELECTED|LVIS_FOCUSED);
    if(state&LVIS_SELECTED){
        auto brush=CreateSolidBrush(ThemeSelection());FrameRect(dc,&rect,brush);
        auto inner=rect;InflateRect(&inner,-1,-1);FrameRect(dc,&inner,brush);DeleteObject(brush);
    }
    if(GetFocus()==list&&(state&LVIS_FOCUSED)&&!(SendMessageW(list,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)){
        InflateRect(&rect,-3,-3);SetTextColor(dc,ThemeForeground());SetBkColor(dc,ThemeListBackground(list));DrawFocusRect(dc,&rect);
    }
    RestoreDC(dc,saved);
}
inline bool ImageGridWheel(UINT message,WPARAM keys){
    if(message!=WM_MOUSEWHEEL)return false;
    if(!(GET_KEYSTATE_WPARAM(keys)&MK_CONTROL)){app.zoomWheel=0;return false;}
    if(app.autoThumbnails){app.autoThumbnails=false;app.thumbnailWidth=std::clamp(((app.activeThumbnailWidth+16)/32)*32,64,256);SaveSettings();}
    int width=WheelThumbnailWidth(app.thumbnailWidth,app.zoomWheel,GET_WHEEL_DELTA_WPARAM(keys));
    if(width!=app.thumbnailWidth){app.thumbnailWidth=width;SetTimer(app.window,ZoomTimer,150,nullptr);Counts(L"サムネイル幅: "+std::to_wstring(width)+L"px");}return true;
}
