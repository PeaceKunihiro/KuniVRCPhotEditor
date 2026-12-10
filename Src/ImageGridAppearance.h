#pragma once
#include <windowsx.h>
// Shared presentation rules; callers keep their own data and cache resolution.
inline std::wstring ImageGridLabel(HDC dc,std::wstring text,int width,bool hideNames){
    auto fits=[&](const std::wstring& value){SIZE size{};GetTextExtentPoint32W(dc,value.c_str(),int(value.size()),&size);return size.cx<=width;};
    if(!hideNames&&!fits(text)){while(!text.empty()&&!fits(text+L"…")){text.pop_back();if(!text.empty()&&text.back()>=0xD800&&text.back()<=0xDBFF)text.pop_back();}text+=L"…";}return text;
}
inline void DrawImageGridSelection(HDC dc,HWND list,int index,bool tile){
    if(!tile||!(ListView_GetItemState(list,index,LVIS_SELECTED)&LVIS_SELECTED))return;RECT rect{};if(!ListView_GetItemRect(list,index,&rect,LVIR_ICON))return;
    InflateRect(&rect,-1,-1);auto brush=CreateSolidBrush(GetSysColor(COLOR_HIGHLIGHT));FrameRect(dc,&rect,brush);InflateRect(&rect,-1,-1);FrameRect(dc,&rect,brush);DeleteObject(brush);
}
inline bool ImageGridWheel(UINT message,WPARAM keys){
    if(message!=WM_MOUSEWHEEL)return false;
    if(!(GET_KEYSTATE_WPARAM(keys)&MK_CONTROL)){app.zoomWheel=0;return false;}
    if(app.autoThumbnails){app.autoThumbnails=false;app.thumbnailWidth=std::clamp(((app.activeThumbnailWidth+16)/32)*32,64,256);SaveSettings();}
    int width=WheelThumbnailWidth(app.thumbnailWidth,app.zoomWheel,GET_WHEEL_DELTA_WPARAM(keys));
    if(width!=app.thumbnailWidth){app.thumbnailWidth=width;SetTimer(app.window,ZoomTimer,150,nullptr);Counts(L"サムネイル幅: "+std::to_wstring(width)+L"px");}return true;
}
