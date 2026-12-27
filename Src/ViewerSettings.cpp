#define NOMINMAX
#include "ViewerSettings.h"
#include "CacheCapacity.h"
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
using namespace winrt::Windows::Data::Json;
bool ParseCacheLimitInput(const std::wstring& text, int& value) {
    if (text.empty() || text.size() > 4 || text.find_first_not_of(L"0123456789") != std::wstring::npos) return false;
    int number = std::stoi(text); if (number < 16 || number > ThumbnailMemoryMaxMB) return false;
    value = number; return true;
}
std::wstring NormalizeFolderAddress(const std::wstring& value) {
    if (value.empty()) throw std::runtime_error("empty path");
    auto p = std::filesystem::absolute(value).lexically_normal(); auto s = p.wstring();
    while (s.size() > p.root_path().wstring().size() && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    return s;
}
bool SameFolderAddress(const std::wstring& a, const std::wstring& b) {
    if (a.empty() || b.empty()) return a == b;
    std::error_code error; bool same = std::filesystem::equivalent(a, b, error);
    return error ? NormalizeFolderAddress(a) == NormalizeFolderAddress(b) : same;
}
UiColors DefaultUiColors(){
    constexpr auto rgb=[](uint32_t r,uint32_t g,uint32_t b){return r|(g<<8)|(b<<16);};
    return {{{rgb(232,238,245),rgb(23,42,67),rgb(0,120,215),rgb(255,255,255),rgb(25,34,48),rgb(255,255,255),rgb(110,134,161)},
             {rgb(32,32,32),rgb(235,235,235),rgb(65,75,85),rgb(255,255,255),rgb(235,235,235),rgb(255,255,255),rgb(145,145,145)}}};
}
uint32_t ParseObservationRgb(const std::wstring& text){
    if(text.size()!=7||text[0]!=L'#'||text.substr(1).find_first_not_of(L"0123456789abcdefABCDEF")!=std::wstring::npos)throw std::runtime_error("RGB code must be #RRGGBB");
    auto rgb=std::stoul(text.substr(1),nullptr,16);
    return ((rgb>>16)&255)|(rgb&0xFF00)|((rgb&255)<<16);
}
std::wstring FormatObservationRgb(uint32_t color){
    wchar_t text[8]{};swprintf_s(text,L"#%02X%02X%02X",color&255,(color>>8)&255,(color>>16)&255);return text;
}
ViewerSettings ParseViewerSettings(const std::string& json) {
    if (json.size() > ViewerSettings::MaxSettingsBytes) throw std::runtime_error("settings limit");
    auto object = JsonObject::Parse(winrt::to_hstring(json)); ViewerSettings settings;
    auto version = object.GetNamedNumber(L"version");
    if (version != 1 && version != 2 && version != 3 && version != 4) throw std::runtime_error("version");
    auto number = [&](const wchar_t* name, int initial, int minimum, int maximum, int step) {
        auto n = object.GetNamedNumber(name, initial);
        if (!std::isfinite(n) || n < minimum || n > maximum || std::fmod(n - minimum, step) != 0) throw std::runtime_error("setting number");
        return static_cast<int>(n);
    };
    settings.shellCategory=number(L"shellCategory",0,0,4,1);
    settings.folderRefreshEnabled=object.GetNamedBoolean(L"folderRefreshEnabled",true);
    settings.folderRefreshMinutes=number(L"folderRefreshMinutes",1,1,ViewerSettings::MaxFolderRefreshMinutes,1);
    settings.settingsSections=number(L"settingsSections",63,0,63,1);
    settings.shellCollapsed=object.GetNamedBoolean(L"shellCollapsed",false);
    settings.shellEdge=object.GetNamedString(L"shellEdge",L"right");
    if(settings.shellEdge!=L"right"&&settings.shellEdge!=L"left"&&settings.shellEdge!=L"bottom")settings.shellEdge=L"right";
    settings.windowWidth=number(L"windowWidth",1280,960,32000,1);
    settings.windowHeight=number(L"windowHeight",720,540,32000,1);
    settings.backgroundPath=object.GetNamedString(L"backgroundPath",L"");if(settings.backgroundPath.size()>32767||std::any_of(settings.backgroundPath.begin(),settings.backgroundPath.end(),[](wchar_t c){return c<32;}))throw std::runtime_error("background path");
    if(object.HasKey(L"backgroundCopies")){auto list=object.GetNamedArray(L"backgroundCopies");if(list.Size()>1024)throw std::runtime_error("background history limit");for(auto entry:list){auto item=entry.GetObject();auto path=std::wstring(item.GetNamedString(L"path")),hash=std::wstring(item.GetNamedString(L"fingerprint"));if(path.size()>32767||hash.size()!=32)throw std::runtime_error("background history entry");settings.backgroundCopies.push_back({path,hash});if(item.HasKey(L"darkTheme"))settings.backgroundThemes[path]=item.GetNamedBoolean(L"darkTheme");}}
    settings.fontName=object.GetNamedString(L"fontName",L"");if(settings.fontName.size()>=32||std::any_of(settings.fontName.begin(),settings.fontName.end(),[](wchar_t c){return c<32;}))throw std::runtime_error("font name");settings.fontPt=number(L"fontPt",12,10,24,2);
    settings.idLinks=object.HasKey(L"pageButtons")?object.GetNamedBoolean(L"pageButtons"):object.GetNamedBoolean(L"idLinks",true);
    settings.sortMode=number(L"sortMode",0,0,3,1);
    settings.mdbEnabled=object.GetNamedBoolean(L"mdbEnabled",false);settings.mdbMode=number(L"mdbMode",0,0,2,1);settings.mdbCapacityMB=number(L"mdbCapacityMB",100,100,4000,1);settings.categoryMode=number(L"categoryMode",0,0,6,1);if(settings.categoryMode==3)settings.categoryMode=2;if(!settings.mdbEnabled)settings.categoryMode=0;
    settings.hideFileNames=object.GetNamedBoolean(L"hideFileNames",true);
    auto timestamp=[&](const wchar_t* key){auto value=object.GetNamedValue(key,JsonValue::CreateNumberValue(0));if(value.ValueType()!=JsonValueType::Number)return uint64_t(0);double n=value.GetNumber();return std::isfinite(n)&&n>=0&&n<=253402300799.0&&std::floor(n)==n?uint64_t(n):uint64_t(0);};
    settings.updateAttemptUtc=timestamp(L"updateAttemptUtc");settings.updateSuccessUtc=timestamp(L"updateSuccessUtc");
    settings.showBackupImages=object.GetNamedBoolean(L"showBackupImages",settings.showBackupImages);
    settings.thumbnailWidth = number(L"thumbnailWidth", 128, 64, 256, 32);
    settings.autoThumbnails=object.GetNamedBoolean(L"autoThumbnails",false);
    settings.sideWidth=number(L"sideWidth",400,280,10000,1);settings.sideHeight=number(L"sideHeight",300,120,10000,1);
    settings.residentMode=object.GetNamedBoolean(L"residentMode",false);settings.residentOcr=object.GetNamedBoolean(L"residentOcr",false);
    settings.reuseThumbnailNames=object.GetNamedBoolean(L"reuseThumbnailNames",false);
    settings.diskCache=object.GetNamedBoolean(L"diskCache",settings.diskCache);
    if(object.HasKey(L"uiColors")){
        auto modes=object.GetNamedArray(L"uiColors");
        if(modes.Size()!=2)throw std::runtime_error("UI palette");
        for(unsigned mode=0;mode<2;++mode){
            auto entries=modes.GetAt(mode).GetArray();
            if(entries.Size()!=UiColorCount)throw std::runtime_error("UI palette size");
            for(unsigned row=0;row<UiColorCount;++row)settings.uiColors[mode][row]=ParseObservationRgb(std::wstring(entries.GetAt(row).GetString()));
        }
    }
    if(object.HasKey(L"observationColors")){
        auto modes=object.GetNamedArray(L"observationColors");
        if(modes.Size()!=2)throw std::runtime_error("observation palette modes");
        for(unsigned mode=0;mode<2;++mode){
            auto entries=modes.GetAt(mode).GetArray();
            if(entries.Size()!=10)throw std::runtime_error("observation palette entries");
            for(unsigned row=0;row<10;++row)settings.observationColors[mode][row]=ParseObservationRgb(std::wstring(entries.GetAt(row).GetString()));
        }
    }
    settings.observationWrap=object.GetNamedBoolean(L"observationWrap",true);
    settings.observationAuto=object.GetNamedBoolean(L"observationAuto",false);
    settings.observationAutoFrequency=number(L"observationAutoFrequency",1,1,2,1);
    settings.observationMB=number(L"observationMB",10,1,1000,1);
    settings.memoryCache=object.GetNamedBoolean(L"memoryCache",true);
    settings.bookmarkCache=settings.diskCache&&object.GetNamedBoolean(L"bookmarkCache",false);
    settings.diskCacheMiB=number(L"diskCacheMiB",settings.diskCacheMiB,128,16384,1);
    if(!cache_capacity::SupportsDiskMiB(settings.diskCacheMiB))throw std::runtime_error("disk capacity");
    settings.diskCacheMinutes=number(L"diskCacheMinutes",settings.diskCacheMinutes,1,1440,1);
    settings.diskCacheVisits=number(L"diskCacheVisits",settings.diskCacheVisits,2,100,1);
    settings.performanceMode=number(L"performanceMode",0,0,2,1);
    settings.cacheMB = number(L"thumbnailCacheMB", 100, 16, ThumbnailMemoryMaxMB, 1);
    settings.autoBackup=object.GetNamedBoolean(L"autoBackup",true);
    settings.darkTheme=object.GetNamedBoolean(L"darkTheme",false);
    settings.metadataSearch=object.GetNamedBoolean(L"metadataSearch",false);
    settings.backupLimit=number(L"backupLimit",10,1,1000,1);
    settings.saveHistory = object.GetNamedBoolean(L"saveFolderHistory", true);
    settings.last = object.GetNamedString(L"lastFolder", L"");
    auto copyFolder=object.GetNamedValue(L"lastDirectCopyFolder",JsonValue::CreateNullValue());
    if(copyFolder.ValueType()==JsonValueType::String){
        const auto value=copyFolder.GetString();
        if(value.size()<32768&&std::none_of(value.begin(),value.end(),[](wchar_t c){return c<32;}))
            settings.lastDirectCopyFolder=value.c_str();
    }
    settings.layout = object.GetNamedString(L"sideView", L"right");
    if (settings.layout != L"right" && settings.layout != L"left" && settings.layout != L"bottom" && settings.layout != L"none") throw std::runtime_error("layout");
    auto paths = [&](const wchar_t* key, std::vector<std::wstring>& list, size_t limit) {
        if (!object.HasKey(key)) return;
        // Restoring saved addresses must not probe every remote/missing folder.
        std::unordered_set<std::wstring> seen;
        for (auto item : object.GetNamedArray(key)) {
            auto path = NormalizeFolderAddress(std::wstring(item.GetString()));
            if (seen.insert(path).second) {
                if (list.size() == limit) throw std::runtime_error("path list limit");
                list.push_back(std::move(path));
            }
        }
    };
    if (settings.saveHistory) paths(L"history", settings.history, 10); else settings.last.clear();
    if(settings.saveHistory){
        if(object.HasKey(L"navigation")){
            for(auto item:object.GetNamedArray(L"navigation")){if(settings.navigation.size()>=10)throw std::runtime_error("navigation limit");settings.navigation.push_back(NormalizeFolderAddress(std::wstring(item.GetString())));}
            settings.navigationIndex=number(L"navigationIndex",-1,-1,9,1);
            if((settings.navigation.empty()&&settings.navigationIndex!=-1)||(!settings.navigation.empty()&&(settings.navigationIndex<0||settings.navigationIndex>=int(settings.navigation.size()))))throw std::runtime_error("navigation position");
        }else{settings.navigation.assign(settings.history.rbegin(),settings.history.rend());settings.navigationIndex=int(settings.navigation.size())-1;}
        if(settings.last.empty()){settings.navigation.clear();settings.navigationIndex=-1;}
        else if(settings.navigation.empty()){settings.navigation.push_back(settings.last);settings.navigationIndex=0;}
        else if(_wcsicmp(settings.navigation[settings.navigationIndex].c_str(),settings.last.c_str())!=0){auto it=std::find_if(settings.navigation.begin(),settings.navigation.end(),[&](auto& p){return _wcsicmp(p.c_str(),settings.last.c_str())==0;});if(it!=settings.navigation.end())settings.navigationIndex=int(it-settings.navigation.begin());else{settings.navigation.push_back(settings.last);if(settings.navigation.size()>10)settings.navigation.erase(settings.navigation.begin());settings.navigationIndex=int(settings.navigation.size())-1;}}
    }
    paths(L"bookmarks", settings.bookmarks, 1000);
    return settings;
}
std::string SerializeViewerSettings(const ViewerSettings& settings) {
    JsonObject object;
    if(settings.backgroundCopies.size()>1024)throw std::runtime_error("background history limit");JsonArray copies;for(auto& copy:settings.backgroundCopies){JsonObject item;item.Insert(L"path",JsonValue::CreateStringValue(copy.first));item.Insert(L"fingerprint",JsonValue::CreateStringValue(copy.second));auto theme=settings.backgroundThemes.find(copy.first);if(theme!=settings.backgroundThemes.end())item.Insert(L"darkTheme",JsonValue::CreateBooleanValue(theme->second));copies.Append(item);}object.Insert(L"backgroundCopies",copies);
    object.Insert(L"backgroundPath",JsonValue::CreateStringValue(settings.backgroundPath));
    object.Insert(L"mdbEnabled",JsonValue::CreateBooleanValue(settings.mdbEnabled));object.Insert(L"mdbMode",JsonValue::CreateNumberValue(settings.mdbMode));object.Insert(L"mdbCapacityMB",JsonValue::CreateNumberValue(settings.mdbCapacityMB));object.Insert(L"categoryMode",JsonValue::CreateNumberValue(settings.mdbEnabled?(settings.categoryMode==3?2:settings.categoryMode):0));
    object.Insert(L"hideFileNames",JsonValue::CreateBooleanValue(settings.hideFileNames));
    object.Insert(L"updateAttemptUtc",JsonValue::CreateNumberValue(double(settings.updateAttemptUtc)));
    object.Insert(L"updateSuccessUtc",JsonValue::CreateNumberValue(double(settings.updateSuccessUtc)));
    object.Insert(L"version", JsonValue::CreateNumberValue(4));
    object.Insert(L"pageButtons",JsonValue::CreateBooleanValue(settings.idLinks));
    object.Insert(L"sortMode",JsonValue::CreateNumberValue(settings.sortMode));
    object.Insert(L"showBackupImages",JsonValue::CreateBooleanValue(settings.showBackupImages));
    JsonArray navigation;if(settings.saveHistory)for(auto& path:settings.navigation)navigation.Append(JsonValue::CreateStringValue(path));object.Insert(L"navigation",navigation);object.Insert(L"navigationIndex",JsonValue::CreateNumberValue(settings.saveHistory?settings.navigationIndex:-1));
    object.Insert(L"lastFolder", JsonValue::CreateStringValue(settings.saveHistory ? settings.last : L""));
    object.Insert(L"lastDirectCopyFolder", JsonValue::CreateStringValue(settings.lastDirectCopyFolder));
    object.Insert(L"sideView", JsonValue::CreateStringValue(settings.layout));
    object.Insert(L"shellCategory",JsonValue::CreateNumberValue(settings.shellCategory));
    object.Insert(L"folderRefreshEnabled",JsonValue::CreateBooleanValue(settings.folderRefreshEnabled));
    object.Insert(L"folderRefreshMinutes",JsonValue::CreateNumberValue(settings.folderRefreshMinutes));
    object.Insert(L"shellCollapsed",JsonValue::CreateBooleanValue(settings.shellCollapsed));
    object.Insert(L"shellEdge",JsonValue::CreateStringValue(settings.shellEdge));
    object.Insert(L"settingsSections",JsonValue::CreateNumberValue(settings.settingsSections));
    object.Insert(L"windowWidth",JsonValue::CreateNumberValue(settings.windowWidth));
    object.Insert(L"windowHeight",JsonValue::CreateNumberValue(settings.windowHeight));
    object.Insert(L"thumbnailWidth", JsonValue::CreateNumberValue(settings.thumbnailWidth));
    object.Insert(L"fontName",JsonValue::CreateStringValue(settings.fontName));object.Insert(L"fontPt",JsonValue::CreateNumberValue(settings.fontPt));
    object.Insert(L"autoThumbnails",JsonValue::CreateBooleanValue(settings.autoThumbnails));
    object.Insert(L"sideWidth",JsonValue::CreateNumberValue(settings.sideWidth));object.Insert(L"sideHeight",JsonValue::CreateNumberValue(settings.sideHeight));
    object.Insert(L"residentMode",JsonValue::CreateBooleanValue(settings.residentMode));object.Insert(L"residentOcr",JsonValue::CreateBooleanValue(settings.residentOcr));
    object.Insert(L"reuseThumbnailNames",JsonValue::CreateBooleanValue(settings.reuseThumbnailNames));
    object.Insert(L"diskCache",JsonValue::CreateBooleanValue(settings.diskCache));
    JsonArray modes;
    for(auto& palette:settings.observationColors){
        JsonArray entries;for(auto color:palette)entries.Append(JsonValue::CreateStringValue(FormatObservationRgb(color)));
        modes.Append(entries);
    }
    object.Insert(L"observationColors",modes);
    JsonArray uiModes;
    for(const auto& palette:settings.uiColors){
        JsonArray entries;
        for(auto color:palette)entries.Append(JsonValue::CreateStringValue(FormatObservationRgb(color)));
        uiModes.Append(entries);
    }
    object.Insert(L"uiColors",uiModes);
    object.Insert(L"observationWrap",JsonValue::CreateBooleanValue(settings.observationWrap));
    object.Insert(L"observationAuto",JsonValue::CreateBooleanValue(settings.observationAuto));
    object.Insert(L"observationAutoFrequency",JsonValue::CreateNumberValue(settings.observationAutoFrequency));
    object.Insert(L"observationMB",JsonValue::CreateNumberValue(settings.observationMB));
    object.Insert(L"memoryCache",JsonValue::CreateBooleanValue(settings.memoryCache));
    object.Insert(L"bookmarkCache",JsonValue::CreateBooleanValue(settings.diskCache&&settings.bookmarkCache));
    object.Insert(L"diskCacheMiB",JsonValue::CreateNumberValue(settings.diskCacheMiB));
    object.Insert(L"diskCacheMinutes",JsonValue::CreateNumberValue(settings.diskCacheMinutes));
    object.Insert(L"diskCacheVisits",JsonValue::CreateNumberValue(settings.diskCacheVisits));
    object.Insert(L"performanceMode",JsonValue::CreateNumberValue(settings.performanceMode));
    object.Insert(L"thumbnailCacheMB", JsonValue::CreateNumberValue(settings.cacheMB));
    object.Insert(L"autoBackup",JsonValue::CreateBooleanValue(settings.autoBackup));
    object.Insert(L"darkTheme",JsonValue::CreateBooleanValue(settings.darkTheme));
    object.Insert(L"metadataSearch",JsonValue::CreateBooleanValue(settings.metadataSearch));
    object.Insert(L"backupLimit",JsonValue::CreateNumberValue(settings.backupLimit));
    object.Insert(L"saveFolderHistory", JsonValue::CreateBooleanValue(settings.saveHistory));
    JsonArray history; if (settings.saveHistory) for (auto& p : settings.history) history.Append(JsonValue::CreateStringValue(p));
    object.Insert(L"history", history);
    JsonArray bookmarks; for (auto& p : settings.bookmarks) bookmarks.Append(JsonValue::CreateStringValue(p)); object.Insert(L"bookmarks", bookmarks);
    auto result = winrt::to_string(object.Stringify());
    if (result.size() > ViewerSettings::MaxSettingsBytes) throw std::runtime_error("settings limit"); return result;
}

ViewerSettings InitialViewerSettings(const std::optional<std::string>& json,const std::function<bool()>& query){
    auto settings=json?ParseViewerSettings(*json):ViewerSettings{};
    // Validate before querying Windows, and never treat an explicit false as missing.
    if(!json||!JsonObject::Parse(winrt::to_hstring(*json)).HasKey(L"darkTheme")){
        try{settings.darkTheme=query();}catch(...){settings.darkTheme=false;}
    }
    return settings;
}
bool DarkThemeFromForeground(unsigned red,unsigned green,unsigned blue){return 2*red+5*green+blue>8*128;}
