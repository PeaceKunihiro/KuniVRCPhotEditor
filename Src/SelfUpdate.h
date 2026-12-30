#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <filesystem>
#include <string>
#include <ostream>
enum class UpdateLaunch {
    Startup, Apply, Restart,
#ifdef KUNI_ENABLE_TESTS
    TestParent, TestHold
#endif
};
bool DispatchSelfUpdate(UpdateLaunch launch,const wchar_t* const* args,int& result);
void ConfirmSelfUpdate();
std::filesystem::path PrepareSelfUpdate(const std::filesystem::path& executable);
bool StartSelfUpdate(const std::filesystem::path& job);
void RunSelfUpdateTests(const std::filesystem::path&,std::ostream&);
std::filesystem::path SelfUpdateDownloadPath(const std::wstring&);
bool NormalApplicationLaunch();
