#pragma once
#include <windows.h>
#include <string>
#include <functional>
struct Pixels;
struct Result;
bool HasBackdrop();
bool UsesBackdrop(HWND);
void PaintBackdrop(HWND,HDC,const RECT&);
HBRUSH BackdropBrush(HWND,HDC);
void SyncBackdrop();
void InstallBackdropControls();
void RequestBackdrop(const std::wstring&,int theme=-1);
void RememberBackdropTheme();
void AcceptBackdrop(Result&);
void ChooseBackdrop();
void ShowBackdropDialog(const std::function<void(HWND)>& inspect={},const std::function<std::wstring(HWND)>& choose={});
void LoadBackdropJob(Result&);
void ClearBackdrop(bool persist=true);
void DrawBackdropPixels(HDC,const RECT&,const Pixels&);
Pixels ReadBackdrop(const std::wstring&,unsigned maxWidth=4096,unsigned maxHeight=4096);

void SwapUiBackdrop(Pixels&,const std::wstring&);

int UiCaptionHeight();void RefreshUiCaption();void DrawUiCaption(HDC);bool UiCaptionMessage(HWND,UINT,WPARAM,LPARAM,LRESULT&);
