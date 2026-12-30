#pragma once
#include <filesystem>
#include <string>
#include <vector>
#include <utility>
std::string ReadSettingsSection(const std::filesystem::path&,const wchar_t* key,const wchar_t* legacy,bool& fromLegacy);
void WriteSettingsSection(const std::filesystem::path&,const wchar_t* key,const std::string&,const wchar_t* legacy=L"");
std::string ReadViewerSettingsFile(const std::filesystem::path&);
void WriteViewerSettingsFile(const std::filesystem::path&,const std::string&,
    const std::vector<std::pair<std::wstring,std::string>>& sections = {});
std::filesystem::path AppDataFile(const std::filesystem::path&,const wchar_t* name);

std::filesystem::path RuntimeDataDirectory(const std::filesystem::path&,const wchar_t* name);
std::filesystem::path ObservationDataFile(const std::filesystem::path&);
std::wstring RuntimeStorageWarning();

std::filesystem::path SettingsDataFile(const std::filesystem::path&);
std::filesystem::path AppDirectory();

void WriteSettingsSections(const std::filesystem::path&,const std::vector<std::pair<std::wstring,std::string>>&);
void ImportLegacySettings(const std::filesystem::path&);
