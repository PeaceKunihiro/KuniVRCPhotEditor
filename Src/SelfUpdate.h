#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <filesystem>
#include <string>
#include <ostream>
bool DispatchSelfUpdate(PWSTR command,int& result);
void ConfirmSelfUpdate();
std::filesystem::path PrepareSelfUpdate(const std::filesystem::path& executable);
bool StartSelfUpdate(const std::filesystem::path& job);
void RunSelfUpdateTests(const std::filesystem::path&,std::ostream&);
std::filesystem::path SelfUpdateDownloadPath(const std::wstring&);
bool NormalApplicationLaunch();
