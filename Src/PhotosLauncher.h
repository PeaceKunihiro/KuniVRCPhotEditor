#pragma once
#include <windows.h>
#include <filesystem>
#include <functional>
#include <string>
#include <ostream>
struct ImageViewerLaunch {
    HRESULT status=E_FAIL;
    bool chooseExecutable=false;
    std::wstring detail,stage;
};
struct ImageViewerHooks {
    std::function<HRESULT(const std::wstring&,std::wstring&)> photos;
    std::function<HRESULT(const std::wstring&)> associated;
    std::function<HRESULT(const std::wstring&,const std::wstring&)> executable;
};
ImageViewerLaunch LaunchImageViewer(const std::wstring&,const std::wstring&,bool exeOnly=false,const ImageViewerHooks* hooks=nullptr);
std::wstring ReadImageViewerExecutable(const std::filesystem::path&);
void SaveImageViewerExecutable(const std::filesystem::path&,const std::wstring&);
std::wstring ImageViewerCommandLine(const std::wstring&,const std::wstring&);
bool ShowImageViewerSettings(const std::wstring& failure=L"",const std::function<void(HWND)>& inspect={},const std::filesystem::path& root={});
void FinishImageViewerRequest(const std::wstring&,const std::wstring&,bool);
void RunImageViewerLaunchTests(const std::filesystem::path&,std::ostream&);
