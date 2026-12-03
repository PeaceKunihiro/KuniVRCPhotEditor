#pragma once
#include <windows.h>
#include <filesystem>
#include <atomic>
#include <functional>
#include <string>
#include <vector>
#include <ostream>
struct SevenZipOptions {
    bool enabled=false,seven=false,encrypted=false,encryptNames=false;
    int level=5;
    std::wstring executable;
};
struct SevenZipResult {DWORD code=0;std::string output;};
const SevenZipOptions& GetSevenZipOptions();
bool PrepareSevenZip(SevenZipOptions&,std::wstring&);
void ShowExportSettings(const std::function<void(HWND)>& inspect={});
SevenZipResult RunSevenZip(const SevenZipOptions&,const std::vector<std::wstring>&,
    const std::filesystem::path&,const std::wstring&,std::atomic<bool>&,DWORD timeout=0);
std::wstring ProbeSevenZip(const SevenZipOptions&,std::atomic<bool>&);
void ValidateSevenZipPassword(const SevenZipOptions&,const std::wstring&);
void RunSevenZipSettingsTests(const std::filesystem::path&,std::ostream&);
struct SevenZipStreamResult {DWORD code=0;std::string text,diagnostic;uint64_t bytes=0;bool truncated=false;};
SevenZipStreamResult RunSevenZipSeparated(const SevenZipOptions&,const std::vector<std::wstring>&,
 const std::filesystem::path&,const std::wstring&,std::atomic<bool>&,
 const std::function<void(const void*,size_t)>& sink={},uint64_t limit=1048576,DWORD timeout=120000);
