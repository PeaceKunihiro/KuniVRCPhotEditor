#include "ViewerRuntime.h"
namespace {
std::recursive_mutex storageMutex;
// Serialize the complete read/modify/replace cycle across app instances.
class SettingsLock {
    HANDLE handle=nullptr;
public:
    explicit SettingsLock(fs::path file){
        auto folder=file.parent_path();
        if(folder.filename()==L"Data")folder=folder.parent_path();
        auto key=fs::absolute(folder).lexically_normal().wstring();
        uint64_t hash=14695981039346656037ull;
        for(auto c:key){hash^=uint64_t(towlower(c));hash*=1099511628211ull;}
        auto name=L"Local\\KuniVRCPhotEditor.Settings."+std::to_wstring(hash);
        handle=CreateMutexW(nullptr,FALSE,name.c_str());
        if(!handle)winrt::throw_last_error();
        auto wait=WaitForSingleObject(handle,15000);
        if(wait!=WAIT_OBJECT_0&&wait!=WAIT_ABANDONED){CloseHandle(handle);handle=nullptr;throw std::runtime_error("settings lock timeout");}
    }
    ~SettingsLock(){if(handle){ReleaseMutex(handle);CloseHandle(handle);}}
    SettingsLock(const SettingsLock&)=delete;
    SettingsLock& operator=(const SettingsLock&)=delete;
};
void CheckSettingsProtection(const fs::path& file){
    if(app.settingsProtected&&file==app.settings)throw std::runtime_error("Settings are protected after a read failure");
}
std::string ReadBytes(const fs::path& path,size_t limit=ViewerSettings::MaxSettingsBytes){std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("storage read failed");in.seekg(0,std::ios::end);auto size=in.tellg();if(size<0||uint64_t(size)>limit)throw std::runtime_error("storage size limit");std::string bytes(size_t(size),'\0');in.seekg(0);if(!bytes.empty()&&!in.read(bytes.data(),std::streamsize(bytes.size())))throw std::runtime_error("storage read failed");return bytes;}
std::wstring Unique(){GUID g{};winrt::check_hresult(CoCreateGuid(&g));wchar_t s[40]{};StringFromGUID2(g,s,40);return s;}
void SafeDirectory(const fs::path& path){fs::create_directories(path);auto a=GetFileAttributesW(path.c_str());if(a==INVALID_FILE_ATTRIBUTES||!(a&FILE_ATTRIBUTE_DIRECTORY)||(a&FILE_ATTRIBUTE_REPARSE_POINT))throw std::runtime_error("redirected data folder");}
void NewBytes(const fs::path& path,const std::string& bytes){HANDLE h=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);if(h==INVALID_HANDLE_VALUE)winrt::throw_last_error();bool ok=true;size_t at=0;while(at<bytes.size()){DWORD written=0;if(!WriteFile(h,bytes.data()+at,DWORD(std::min<size_t>(65536,bytes.size()-at)),&written,nullptr)||!written){ok=false;break;}at+=written;}if(ok)ok=FlushFileBuffers(h)!=FALSE;CloseHandle(h);if(!ok){DeleteFileW(path.c_str());throw std::runtime_error("storage write failed");}}
void Atomic(const fs::path& path,const std::string& bytes,bool replace=true){auto temp=path;temp+=L"."+Unique()+L".tmp";bool created=false;try{NewBytes(temp,bytes);created=true;if(ReadBytes(temp,16*1024*1024)!=bytes)throw std::runtime_error("storage verification failed");if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH|(replace?MOVEFILE_REPLACE_EXISTING:0)))winrt::throw_last_error();}catch(...){if(created)DeleteFileW(temp.c_str());throw;}}
fs::path LegacyDirectory(const fs::path& folder){auto base=folder.filename()==L"Data"?folder.parent_path():folder;SafeDirectory(base/L"Data");SafeDirectory(base/L"Data"/L"Legacy");return base/L"Data"/L"Legacy";}
void Archive(const fs::path& old,const std::string& expected){if(!fs::exists(old)||ReadBytes(old,ViewerSettings::MaxSettingsBytes)!=expected)return;auto to=LegacyDirectory(old.parent_path())/(old.filename().wstring()+L"."+Unique()+L".legacy");if(!MoveFileExW(old.c_str(),to.c_str(),MOVEFILE_WRITE_THROUGH))winrt::throw_last_error();}
fs::path SettingsFile(const fs::path& folder){return !app.settings.empty()&&AppDirectory()==folder?app.settings:SettingsDataFile(folder);}
JsonObject Root(const fs::path& file){if(!fs::exists(file)){auto root=JsonObject::Parse(winrt::to_hstring(SerializeViewerSettings(ViewerSettings{})));root.Remove(L"darkTheme");return root;}auto bytes=ReadBytes(file);ParseViewerSettings(bytes);return JsonObject::Parse(winrt::to_hstring(bytes));}
void SaveRoot(const fs::path& file,const JsonObject& value){auto bytes=winrt::to_string(value.Stringify());ParseViewerSettings(bytes);if(fs::exists(file)){auto old=ReadBytes(file);auto json=JsonObject::Parse(winrt::to_hstring(old));if(json.GetNamedNumber(L"version")<4){auto archive=LegacyDirectory(file.parent_path())/(L"settings-before-v062-"+Unique()+L".legacy");NewBytes(archive,old);}}Atomic(file,bytes);}
}
std::string ReadSettingsSection(const fs::path& folder,const wchar_t* key,const wchar_t* legacy,bool& fromLegacy){std::lock_guard<std::recursive_mutex> lock(storageMutex);fromLegacy=false;auto file=SettingsFile(folder);SettingsLock guard(file);auto root=Root(file);if(root.HasKey(key))return winrt::to_string(root.GetNamedObject(key).Stringify());auto old=folder/legacy;if(legacy&&*legacy&&fs::exists(old)){fromLegacy=true;return ReadBytes(old,ViewerSettings::MaxSettingsBytes);}return {};}
void WriteSettingsSections(const fs::path& folder,const std::vector<std::pair<std::wstring,std::string>>& sections){
    std::lock_guard<std::recursive_mutex> lock(storageMutex);
    auto file=SettingsFile(folder);CheckSettingsProtection(file);SettingsLock guard(file);
    auto root=Root(file);
    for(auto& section:sections)root.Insert(section.first,JsonObject::Parse(winrt::to_hstring(section.second)));
    root.Insert(L"version",JsonValue::CreateNumberValue(4));
    SaveRoot(file,root);
}
void WriteSettingsSection(const fs::path& folder,const wchar_t* key,const std::string& bytes,const wchar_t* legacy){
    std::lock_guard<std::recursive_mutex> lock(storageMutex);
    auto file=SettingsFile(folder);SettingsLock guard(file);
    WriteSettingsSections(folder,{{key,bytes}});
    if(legacy&&*legacy){auto old=folder/legacy;if(fs::exists(old)&&ReadBytes(old,ViewerSettings::MaxSettingsBytes)==bytes){try{Archive(old,bytes);}catch(...){}}}
}
std::string ReadViewerSettingsFile(const fs::path& file){return ReadBytes(file);}
void WriteViewerSettingsFile(const fs::path& file,const std::string& bytes,
    const std::vector<std::pair<std::wstring,std::string>>& sections){
    std::lock_guard<std::recursive_mutex> lock(storageMutex);
    CheckSettingsProtection(file);
    SettingsLock guard(file);
    auto root=Root(file),ui=JsonObject::Parse(winrt::to_hstring(bytes));
    for(auto pair:ui)root.Insert(pair.Key(),pair.Value());
    for(const auto& [key,value]:sections)root.Insert(key,JsonObject::Parse(winrt::to_hstring(value)));
    SaveRoot(file,root);
}
fs::path AppDataFile(const fs::path& folder,const wchar_t* name){
    std::lock_guard<std::recursive_mutex> lock(storageMutex);auto old=folder/name,now=folder/L"Data"/name;
    try{SafeDirectory(folder/L"Data");if(!fs::exists(old))return now;
        if(fs::exists(now)){JsonObject::Parse(winrt::to_hstring(ReadBytes(now,8*1024*1024)));if(fs::exists(old)){auto bytes=ReadBytes(old,ViewerSettings::MaxSettingsBytes);Archive(old,bytes);}return now;}
        if(fs::exists(old)){auto bytes=ReadBytes(old,ViewerSettings::MaxSettingsBytes);JsonObject::Parse(winrt::to_hstring(bytes));Atomic(now,bytes,false);if(ReadBytes(now,8*1024*1024)!=bytes)throw std::runtime_error("data migration mismatch");Archive(old,bytes);}
        return now;
    }catch(...){if(fs::exists(now))return now;if(fs::exists(old))return old;return now;}
}

namespace {
std::map<std::wstring,fs::path> runtimeLocations;
std::wstring runtimeWarning;
std::pair<DWORD,uint64_t> StorageIdentity(const fs::path& path){
    HANDLE handle=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(handle==INVALID_HANDLE_VALUE)winrt::throw_last_error();
    BY_HANDLE_FILE_INFORMATION info{};bool ok=GetFileInformationByHandle(handle,&info)!=FALSE;CloseHandle(handle);
    if(!ok)throw std::runtime_error("data identity unavailable");
    if(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)throw std::runtime_error("redirected data");
    return {info.dwVolumeSerialNumber,(uint64_t(info.nFileIndexHigh)<<32)|info.nFileIndexLow};
}
fs::path ConsolidateRuntime(const fs::path& folder,const fs::path& old,const fs::path& target){
    std::lock_guard<std::recursive_mutex> lock(storageMutex);
    auto key=fs::absolute(target).lexically_normal().wstring();
    auto prior=runtimeLocations.find(key);if(prior!=runtimeLocations.end())return prior->second;
    auto selected=target;
    try{
        StorageIdentity(folder);
        SafeDirectory(folder/L"Data");
        if(fs::exists(old)){
            if(old.parent_path()!=folder)StorageIdentity(old.parent_path());
            if(fs::exists(target))throw std::runtime_error("both old and new data locations exist");
            auto before=StorageIdentity(old);
            if(!MoveFileExW(old.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH))winrt::throw_last_error();
            try{
                if(StorageIdentity(target)!=before)throw std::runtime_error("data move identity mismatch");
            }catch(...){
                MoveFileExW(target.c_str(),old.c_str(),MOVEFILE_WRITE_THROUGH);throw;
            }
        }
        if(fs::exists(target))StorageIdentity(target);
    }catch(...){
        selected=old;runtimeWarning=L"保存先の統合が完了していません。旧保存先を利用しています。競合・アクセス権・使用中のファイルを確認してください。";
    }
    runtimeLocations.emplace(key,selected);return selected;
}
}
fs::path RuntimeDataDirectory(const fs::path& folder,const wchar_t* name){
    if(wcscmp(name,L"MetadataDB")&&wcscmp(name,L"ThumbnailDiskCache"))throw std::runtime_error("unsupported data directory");
    return ConsolidateRuntime(folder,folder/name,folder/L"Data"/name);
}
fs::path ObservationDataFile(const fs::path& folder){
    auto path=ConsolidateRuntime(folder,folder/L"Observation"/L"events.txt",folder/L"Data"/L"observation-events.txt");
    // Only an empty former observation directory can be removed.
    std::error_code error;
    auto old=folder/L"Observation";
    if(path.parent_path()!=old&&fs::is_directory(old,error)&&fs::is_empty(old,error))fs::remove(old,error);
    return path;
}
std::wstring RuntimeStorageWarning(){std::lock_guard<std::recursive_mutex> lock(storageMutex);return runtimeWarning;}

namespace {
void MergeMissing(JsonObject target,const JsonObject& legacy,int depth=0){
    if(depth>16)throw std::runtime_error("settings nesting limit");
    for(auto pair:legacy){
        if(!target.HasKey(pair.Key()))target.Insert(pair.Key(),pair.Value());
        else if(pair.Value().ValueType()==JsonValueType::Object&&target.GetNamedValue(pair.Key()).ValueType()==JsonValueType::Object)
            MergeMissing(target.GetNamedObject(pair.Key()),pair.Value().GetObject(),depth+1);
    }
}
}
fs::path SettingsDataFile(const fs::path& folder){
    std::lock_guard<std::recursive_mutex> lock(storageMutex);
    auto old=folder/L"settings.json",target=folder/L"Data"/L"settings.json";
    SettingsLock guard(target);
    if(fs::exists(old)&&fs::exists(target)){
        StorageIdentity(folder);StorageIdentity(old);StorageIdentity(target);
        auto oldBytes=ReadBytes(old),newBytes=ReadBytes(target);
        auto previous=Root(old),current=Root(target);
        MergeMissing(current,previous);
        // Preserve both inputs before publishing the merged settings.
        auto archive=LegacyDirectory(folder);
        NewBytes(archive/(L"settings-before-merge-"+Unique()+L".legacy"),newBytes);
        NewBytes(archive/(L"settings-old-before-merge-"+Unique()+L".legacy"),oldBytes);
        SaveRoot(target,current);
        Archive(old,oldBytes);
        runtimeWarning=L"旧新設定を保全して統合しました。同じ項目はData側の値を優先しています。";
        return target;
    }
    return ConsolidateRuntime(folder,old,target);
}
fs::path AppDirectory(){
    auto parent=app.settings.parent_path();
    return app.settings.filename()==L"settings.json"&&parent.filename()==L"Data"?parent.parent_path():parent;
}

void ImportLegacySettings(const fs::path& folder){
    std::lock_guard<std::recursive_mutex> lock(storageMutex);
    auto file=SettingsFile(folder);CheckSettingsProtection(file);SettingsLock guard(file);
    for(auto entry:std::vector<std::pair<const wchar_t*,const wchar_t*>>{{L"ocr",L"ocr-settings.json"},{L"recording",L"stage3-settings.json"}}){
        auto old=folder/entry.second;
        if(!fs::exists(old))continue;
        try{
            auto root=Root(file);if(root.HasKey(entry.first))continue;
            auto bytes=ReadBytes(old,ViewerSettings::MaxSettingsBytes);
            auto value=JsonObject::Parse(winrt::to_hstring(bytes));
            if(value.GetNamedNumber(L"version")!=1)throw std::runtime_error("legacy section version");
            if(wcscmp(entry.first,L"ocr")==0){
                auto fps=value.GetNamedNumber(L"fps"),seconds=value.GetNamedNumber(L"seconds");
                if(fps<5||fps>15||seconds<1||seconds>30||floor(fps)!=fps||floor(seconds)!=seconds)throw std::runtime_error("legacy OCR range");
                value.GetNamedBoolean(L"highPrecision",false);value.GetNamedBoolean(L"showHighPrecision",false);
            }else{
                value.GetNamedBoolean(L"saveUserIds",false);value.GetNamedBoolean(L"saveGroupIds",true);
                value.GetNamedString(L"logFolder",L"");value.GetNamedString(L"photoFolder",L"");
            }
            root.Insert(entry.first,value);root.Insert(L"version",JsonValue::CreateNumberValue(4));
            SaveRoot(file,root);Archive(old,bytes);
        }catch(...){runtimeWarning=L"旧設定の一部を統合できませんでした。旧ファイルを保全しています。保存先と設定内容を確認してください。";}
    }
}
