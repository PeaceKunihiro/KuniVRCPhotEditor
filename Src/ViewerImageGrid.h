#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>

struct Result;
struct Job;

INT_PTR ShowCacheLimitDialog(int& mb);
void UpdateThumbnailSpacing();
void ArrangeImages();
void ResetThumbnailTracking();
void ScheduleThumbnails();
size_t ImageListBytes(HIMAGELIST images);
HIMAGELIST CreateThumbnails(int width, int& slots, size_t& retained);
void ApplyThumbnailSize(bool force = false,int newBudgetMB=0);
HIMAGELIST CreateThumbnailsForBudget(int width,int mb,int& slots,size_t& retained);
void InstallThumbnails(HIMAGELIST images,int slots,size_t retained);
int WheelThumbnailWidth(int width, int& remainder, int delta);
LRESULT CALLBACK ImagesProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR);
void ChangeCacheLimit(int mb);
void CommitDisplay(std::vector<std::wstring> files,const std::wstring& preserve,bool keepView=false,bool reuseThumbnails=false,int sortedMode=-1);
HWND CreateImageGrid(HWND parent,int id,bool sharedImages=false);
void SetImageGridSpacing(HWND,int width,bool hideNames,int extraLines=0);
void UpdateMdbDisplayPriority();
void CheckMemoryWarning();
bool OwnThumbnailRequest(const Job& job);
void AcceptThumbnailResult(Result& result);
