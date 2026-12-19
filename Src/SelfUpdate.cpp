#include "ViewerRuntime.h"
#include "SelfUpdate.h"
#include "AppVersion.h"
#include <tlhelp32.h>
#include <winver.h>
#include <chrono>
#include <wincrypt.h>
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"version.lib")
namespace {
struct Handle {
    HANDLE h=nullptr;
    explicit Handle(HANDLE value=nullptr):h(value){}
    ~Handle(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
};
fs::path ModulePath(){wchar_t path[32768]{};if(!GetModuleFileNameW(nullptr,path,32768))winrt::throw_last_error();return fs::path(path);}
std::wstring UpdateId(){GUID value{};winrt::check_hresult(CoCreateGuid(&value));wchar_t text[40]{};StringFromGUID2(value,text,40);return text;}
void SafePath(const fs::path& path){
    for(auto current=fs::absolute(path);!current.empty();current=current.parent_path()){
        auto attributes=GetFileAttributesW(current.c_str());
        if(attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT))throw std::runtime_error("Redirected update path");
        if(current==current.parent_path())break;
    }
}
std::string Bytes(const fs::path& path){if(fs::file_size(path)>100ull*1024*1024)throw std::runtime_error("Update file too large");std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("Update file unreadable");return std::string(std::istreambuf_iterator<char>(in),{});}
std::wstring UpdateDigest(const std::wstring& path){
    Handle file(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(file.h==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot open update for verification");
    LARGE_INTEGER size{};if(!GetFileSizeEx(file.h,&size)||size.QuadPart<0||size.QuadPart>100ll*1024*1024)throw std::runtime_error("Update verification size limit");
    struct Hash {HCRYPTPROV provider=0;HCRYPTHASH value=0;~Hash(){if(value)CryptDestroyHash(value);if(provider)CryptReleaseContext(provider,0);}} hash;
    if(!CryptAcquireContextW(&hash.provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)||!CryptCreateHash(hash.provider,CALG_SHA_256,0,0,&hash.value))throw std::runtime_error("Update hash unavailable");
    BYTE buffer[65536];DWORD count=0;
    for(;;){if(!ReadFile(file.h,buffer,sizeof(buffer),&count,nullptr))throw std::runtime_error("Update verification read failed");if(!count)break;if(!CryptHashData(hash.value,buffer,count,0))throw std::runtime_error("Update hash failed");}
    BYTE digest[32];DWORD length=32;if(!CryptGetHashParam(hash.value,HP_HASHVAL,digest,&length,0))throw std::runtime_error("Update hash failed");
    std::wstring result;for(auto byte:digest){result+=L"0123456789abcdef"[byte>>4];result+=L"0123456789abcdef"[byte&15];}return result;
}
void WriteUpdateFile(const fs::path& path,const std::string& bytes){
    SafePath(path);
    auto temporary=path;temporary+=L"."+UpdateId()+L".tmp";
    Handle file(CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(file.h==INVALID_HANDLE_VALUE)winrt::throw_last_error();
    DWORD written=0;
    if(!WriteFile(file.h,bytes.data(),DWORD(bytes.size()),&written,nullptr)||written!=bytes.size()||!FlushFileBuffers(file.h))throw std::runtime_error("Update record write failed");
    CloseHandle(file.h);file.h=nullptr;
    if(!MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))winrt::throw_last_error();
}
JsonObject UpdateJson(const fs::path& path){if(fs::file_size(path)>65536)throw std::runtime_error("Update record size");return JsonObject::Parse(winrt::to_hstring(Bytes(path)));}
std::wstring FileVersion(const fs::path& path){
    SafePath(path);auto bytes=Bytes(path);
    if(bytes.size()<sizeof(IMAGE_DOS_HEADER))throw std::runtime_error("Invalid executable");
    IMAGE_DOS_HEADER dos{};memcpy(&dos,bytes.data(),sizeof(dos));
    if(dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<0||size_t(dos.e_lfanew)+sizeof(IMAGE_NT_HEADERS64)>bytes.size())throw std::runtime_error("Invalid PE header");
    IMAGE_NT_HEADERS64 nt{};memcpy(&nt,bytes.data()+dos.e_lfanew,sizeof(nt));
    if(nt.Signature!=IMAGE_NT_SIGNATURE||nt.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||nt.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC)throw std::runtime_error("Update must be x64");
    DWORD ignored=0,size=GetFileVersionInfoSizeW(path.c_str(),&ignored);
    if(!size||size>4*1024*1024)throw std::runtime_error("Missing or excessive executable version data");
    std::vector<BYTE> data(size);if(!GetFileVersionInfoW(path.c_str(),0,size,data.data()))winrt::throw_last_error();
    VS_FIXEDFILEINFO* info=nullptr;UINT length=0;
    if(!VerQueryValueW(data.data(),std::wstring(1,wchar_t(92)).c_str(),reinterpret_cast<void**>(&info),&length)||length<sizeof(*info)||info->dwSignature!=0xfeef04bd)throw std::runtime_error("Invalid executable version");
    wchar_t* product=nullptr;UINT productLength=0;
    if(!VerQueryValueW(data.data(),L"\\StringFileInfo\\040904b0\\ProductName",reinterpret_cast<void**>(&product),&productLength)||!product||!productLength||productLength>128||product[productLength-1]!=0||std::wstring_view(product,productLength-1)!=L"KuniVRCPhotEditor")throw std::runtime_error("Update product identity differs");
    auto text=std::to_wstring(HIWORD(info->dwProductVersionMS))+L"."+std::to_wstring(LOWORD(info->dwProductVersionMS))+L"."+std::to_wstring(HIWORD(info->dwProductVersionLS));
    if(LOWORD(info->dwProductVersionLS)!=0||path.filename()!=L"KuniVRCPhotEditor_v"+text+L".exe")throw std::runtime_error("Update filename and version differ");
    HMODULE image=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_AS_DATAFILE|LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if(!image)throw std::runtime_error("Cannot inspect update resources");
    bool notices=FindResourceW(image,MAKEINTRESOURCEW(2101),RT_RCDATA)&&FindResourceW(image,MAKEINTRESOURCEW(2102),RT_RCDATA)&&FindResourceW(image,MAKEINTRESOURCEW(2103),RT_RCDATA);FreeLibrary(image);
    if(!notices)throw std::runtime_error("Missing distribution license resources");
    return text;
}
std::array<unsigned,3> VersionParts(const std::wstring& value){
    std::array<unsigned,3> result{};size_t start=0;
    for(int i=0;i<3;++i){auto end=value.find(L'.',start);auto part=value.substr(start,end==std::wstring::npos?end:end-start);if(part.empty()||part.size()>6||part.find_first_not_of(L"0123456789")!=std::wstring::npos)throw std::runtime_error("Invalid update version");result[i]=std::stoul(part);if(i<2&&end==std::wstring::npos)throw std::runtime_error("Invalid version");if(i==2&&end!=std::wstring::npos)throw std::runtime_error("Invalid version");start=end+1;}
    return result;
}
void ExtractNotices(const fs::path& exe,const fs::path& folder){
    HMODULE image=LoadLibraryExW(exe.c_str(),nullptr,LOAD_LIBRARY_AS_DATAFILE|LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if(!image)winrt::throw_last_error();
    try{
        const wchar_t* names[]{L"THIRD_PARTY_NOTICES.md",L"libwebp-COPYING.txt",L"libwebp-PATENTS.txt"};
        for(int i=0;i<3;++i){auto resource=FindResourceW(image,MAKEINTRESOURCEW(2101+i),RT_RCDATA);auto size=SizeofResource(image,resource);auto data=LockResource(LoadResource(image,resource));if(!data||!size||size>1024*1024)throw std::runtime_error("Invalid license resource");WriteUpdateFile(folder/names[i],std::string(static_cast<const char*>(data),size));}
    }catch(...){FreeLibrary(image);throw;}
    FreeLibrary(image);
}
PROCESS_INFORMATION Launch(const fs::path& exe,const std::wstring& arguments,const fs::path& directory){
    auto command=std::wstring(1,wchar_t(34))+exe.wstring()+wchar_t(34)+L" "+arguments;
    STARTUPINFOW startup{sizeof(startup)};PROCESS_INFORMATION process{};
    if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,directory.c_str(),&startup,&process))winrt::throw_last_error();
    return process;
}
void OtherInstances(const fs::path& root,DWORD parent){
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
    if(snapshot.h==INVALID_HANDLE_VALUE)winrt::throw_last_error();
    PROCESSENTRY32W entry{sizeof(entry)};
    if(!Process32FirstW(snapshot.h,&entry))winrt::throw_last_error();
    do{
        if(entry.th32ProcessID==GetCurrentProcessId()||entry.th32ProcessID==parent||wcsncmp(entry.szExeFile,L"KuniVRCPhotEditor",16)!=0)continue;
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID));
        wchar_t path[32768]{};DWORD size=32768;
        if(!process.h||!QueryFullProcessImageNameW(process.h,0,path,&size))throw std::runtime_error("Cannot check another app process");
        if(fs::path(path).parent_path()==root)throw std::runtime_error("Another application instance is using this folder");
    }while(Process32NextW(snapshot.h,&entry));
}
struct UpdateJob {fs::path file,stage,root,oldExe,newExe;JsonObject json;};
UpdateJob ReadJob(const fs::path& file){
    SafePath(file);auto stage=fs::absolute(file).parent_path();
    if(file.filename()!=L"job.json"||stage.parent_path().filename()!=L"Updates"||stage.parent_path().parent_path().filename()!=L"Data")throw std::runtime_error("Invalid update job location");
    auto root=stage.parent_path().parent_path().parent_path();auto json=UpdateJson(file);
    auto oldName=std::wstring(json.GetNamedString(L"old")),newName=std::wstring(json.GetNamedString(L"new"));
    for(auto& name:{oldName,newName})if(fs::path(name).filename()!=name||name.find(L"KuniVRCPhotEditor_v")!=0||fs::path(name).extension()!=L".exe")throw std::runtime_error("Invalid update filename");
    if(oldName==newName)throw std::runtime_error("Update target equals old executable");
    return {file,stage,root,root/oldName,root/newName,json};
}
void JobState(UpdateJob& job,const wchar_t* state){job.json.Insert(L"state",JsonValue::CreateStringValue(state));WriteUpdateFile(job.file,winrt::to_string(job.json.Stringify()));}
void RecoverUpdates(const fs::path&);
fs::path pendingAck;
bool TestJob(const UpdateJob& job){bool test=false;for(auto& part:job.root)if(part==L"self-test-data")test=true;return test&&job.json.GetNamedBoolean(L"test",false);}
void ApplyJob(UpdateJob job,DWORD parentPid){
    Handle lock(CreateFileW((job.root/L"Data"/L"update.lock").c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(lock.h==INVALID_HANDLE_VALUE)throw std::runtime_error("Another update is in progress");
    auto payload=job.stage/job.newExe.filename();
    Handle payloadLock(CreateFileW(payload.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(payloadLock.h==INVALID_HANDLE_VALUE)throw std::runtime_error("Update payload is in use");
    auto expected=std::wstring(job.json.GetNamedString(L"digest"));
    if(ModulePath().parent_path()!=job.stage||UpdateDigest(payload.wstring())!=expected||FileVersion(payload)!=std::wstring(job.json.GetNamedString(L"version")))throw std::runtime_error("Update payload changed");
    Handle parent(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,parentPid));
    if(!parent.h)throw std::runtime_error("Update parent has already exited");
    wchar_t parentPath[32768]{};DWORD size=32768;
    if(!QueryFullProcessImageNameW(parent.h,0,parentPath,&size)||fs::path(parentPath)!=job.oldExe)throw std::runtime_error("Update parent does not match");
    FILETIME created{},exited{},kernel{},user{};
    if(!GetProcessTimes(parent.h,&created,&exited,&kernel,&user)||std::to_wstring((uint64_t(created.dwHighDateTime)<<32)|created.dwLowDateTime)!=std::wstring(job.json.GetNamedString(L"parentCreated")))throw std::runtime_error("Update parent identity changed");
    WriteUpdateFile(job.stage/L"helper-ready","ready");
    if(WaitForSingleObject(parent.h,TestJob(job)&&job.json.GetNamedBoolean(L"cancelTest",false)?100:120000)!=WAIT_OBJECT_0){JobState(job,L"cancelled");return;}
    OtherInstances(job.root,parentPid);
    const wchar_t* notices[]{L"THIRD_PARTY_NOTICES.md",L"libwebp-COPYING.txt",L"libwebp-PATENTS.txt"};
    std::vector<fs::path> published,replaced;
    bool preserveInstalled=false;
    try{
        if(fs::exists(job.newExe))throw std::runtime_error("New executable already exists");
        if(UpdateDigest(payload.wstring())!=expected)throw std::runtime_error("Update payload changed");
        ExtractNotices(payload,job.stage);
        JobState(job,L"installing");
        // Publish the checked executable without replacing any pre-existing target.
        auto executableTemp=job.root/(job.newExe.filename().wstring()+L"."+job.stage.filename().wstring()+L".part");
        if(!CopyFileW(payload.c_str(),executableTemp.c_str(),TRUE))throw std::runtime_error("Cannot stage the executable in the application folder");
        if(UpdateDigest(executableTemp.wstring())!=expected){DeleteFileW(executableTemp.c_str());throw std::runtime_error("Staged executable differs");}
        if(!MoveFileExW(executableTemp.c_str(),job.newExe.c_str(),MOVEFILE_WRITE_THROUGH)){DeleteFileW(executableTemp.c_str());winrt::throw_last_error();}
        published.push_back(job.newExe);job.json.Insert(L"publishedExe",JsonValue::CreateBooleanValue(true));JobState(job,L"installing");
        for(auto name:notices){
            auto target=job.root/name;SafePath(target);
            if(fs::exists(target)){fs::copy_file(target,job.stage/(std::wstring(name)+L".backup"));replaced.push_back(target);}
            auto temporary=job.root/(std::wstring(name)+L"."+job.stage.filename().wstring()+L".tmp");
            fs::copy_file(job.stage/name,temporary);
            if(!MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))winrt::throw_last_error();
            if(std::find(replaced.begin(),replaced.end(),target)==replaced.end())published.push_back(target);
        }
        if(UpdateDigest(job.newExe.wstring())!=expected)throw std::runtime_error("Installed executable differs");
        JobState(job,L"starting");
        auto child=Launch(job.newExe,L"--updated "+std::wstring(1,wchar_t(34))+job.file.wstring()+wchar_t(34),job.root);Handle process(child.hProcess),thread(child.hThread);
        job.json.Insert(L"childPid",JsonValue::CreateNumberValue(child.dwProcessId));JobState(job,L"starting");
        preserveInstalled=true;
        auto deadline=GetTickCount64()+60000;
        while(!fs::exists(job.stage/L"startup-ok")&&GetTickCount64()<deadline&&WaitForSingleObject(process.h,100)==WAIT_TIMEOUT){}
        if(!fs::exists(job.stage/L"startup-ok")){
            // A live but unconfirmed process may own Data files. Keep both executables and require review.
            if(WaitForSingleObject(process.h,0)==WAIT_TIMEOUT){JobState(job,L"startup-unconfirmed");throw std::runtime_error("New process did not confirm startup; both executables are retained");}
            preserveInstalled=false;throw std::runtime_error("New process failed to initialize");
        }
        JobState(job,L"complete");
    }catch(...){
        if(preserveInstalled){JobState(job,L"startup-unconfirmed");throw;}
        for(auto& target:published){std::error_code ignored;auto reference=job.stage/target.filename();if(fs::exists(target)&&fs::exists(reference)&&UpdateDigest(target.wstring())==UpdateDigest(reference.wstring()))fs::remove(target,ignored);}
        for(auto& target:replaced){auto staged=job.stage/target.filename();if(fs::exists(target)&&UpdateDigest(target.wstring())==UpdateDigest(staged.wstring()))WriteUpdateFile(target,Bytes(job.stage/(target.filename().wstring()+L".backup")));}
        JobState(job,L"failed");
        if(lock.h){CloseHandle(lock.h);lock.h=nullptr;}
        if(fs::exists(job.oldExe)&&!TestJob(job)){auto old=Launch(job.oldExe,L"",job.root);CloseHandle(old.hProcess);CloseHandle(old.hThread);}
        throw;
    }
}
}
fs::path PrepareSelfUpdate(const fs::path& executable){
    if(app.settingsProtected)throw std::runtime_error("Settings cannot be preserved after a read failure");
    auto version=FileVersion(executable);auto old=ModulePath();auto root=old.parent_path();
    auto from=VersionParts(KUNI_VERSION_TEXT),to=VersionParts(version);
    if(!(from<to)||from[0]!=to[0])throw std::runtime_error("Self update requires a newer compatible major version");
    OtherInstances(root,GetCurrentProcessId());
    if(fs::exists(root/executable.filename()))throw std::runtime_error("Update target already exists");
    SafePath(root);auto stage=root/L"Data"/L"Updates"/UpdateId();fs::create_directories(stage);SafePath(stage);
    fs::copy_file(executable,stage/executable.filename());
    ExtractNotices(stage/executable.filename(),stage);
    fs::copy_file(old,stage/old.filename());
    JsonObject json;json.Insert(L"old",JsonValue::CreateStringValue(old.filename().wstring()));json.Insert(L"new",JsonValue::CreateStringValue(executable.filename().wstring()));json.Insert(L"version",JsonValue::CreateStringValue(version));json.Insert(L"digest",JsonValue::CreateStringValue(UpdateDigest((stage/executable.filename()).wstring())));
    FILETIME created{},exited{},kernel{},user{};if(!GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user))winrt::throw_last_error();
    json.Insert(L"parentCreated",JsonValue::CreateStringValue(std::to_wstring((uint64_t(created.dwHighDateTime)<<32)|created.dwLowDateTime)));
    json.Insert(L"state",JsonValue::CreateStringValue(L"prepared"));
    json.Insert(L"helperDigest",JsonValue::CreateStringValue(UpdateDigest((stage/old.filename()).wstring())));
    auto job=stage/L"job.json";WriteUpdateFile(job,winrt::to_string(json.Stringify()));return job;
}
bool StartSelfUpdate(const fs::path& file){
    auto job=ReadJob(file);OtherInstances(job.root,GetCurrentProcessId());
    if(fs::exists(job.stage/L"helper-ready"))throw std::runtime_error("This update was already requested");
    if(!SaveSettings(false))throw std::runtime_error("Settings could not be saved");
    // Verify the settings file is readable and preserve the exact pre-update bytes.
    if(fs::exists(app.settings)){ParseViewerSettings(Bytes(app.settings));WriteUpdateFile(job.stage/L"settings-before.json",Bytes(app.settings));}
    auto child=Launch(job.stage/job.oldExe.filename(),L"--apply-update "+std::wstring(1,wchar_t(34))+file.wstring()+wchar_t(34)+L" "+std::to_wstring(GetCurrentProcessId()),job.stage);
    Handle process(child.hProcess),thread(child.hThread);
    auto end=GetTickCount64()+10000;
    while(!fs::exists(job.stage/L"helper-ready")&&GetTickCount64()<end&&WaitForSingleObject(process.h,50)==WAIT_TIMEOUT){}
    if(!fs::exists(job.stage/L"helper-ready"))throw std::runtime_error("Update helper failed to start");
    return true;
}
bool DispatchSelfUpdate(PWSTR command,int& result){
    (void)command;
    int count=0;auto args=CommandLineToArgvW(GetCommandLineW(),&count);
    struct Arguments{LPWSTR* value;~Arguments(){LocalFree(value);}} cleanup{args};
    if(!args)return false;
    try{
        if(count==3&&std::wstring(args[1])==L"--update-test-hold"){
            auto job=ReadJob(args[2]);if(!TestJob(job)||ModulePath()!=job.oldExe)throw std::runtime_error("Invalid held test process");
            WriteUpdateFile(job.stage/L"hold-ready","ready");auto end=GetTickCount64()+30000;
            while(!fs::exists(job.stage/L"hold-release")&&GetTickCount64()<end)Sleep(50);
            result=0;return true;
        }
        if(count==3&&std::wstring(args[1])==L"--update-test-parent"){
            auto job=ReadJob(args[2]);if(!TestJob(job)||ModulePath()!=job.oldExe)throw std::runtime_error("Invalid update test");
            FILETIME created{},exited{},kernel{},user{};GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user);
            job.json.Insert(L"parentCreated",JsonValue::CreateStringValue(std::to_wstring((uint64_t(created.dwHighDateTime)<<32)|created.dwLowDateTime)));WriteUpdateFile(job.file,winrt::to_string(job.json.Stringify()));
            auto child=Launch(job.stage/job.oldExe.filename(),L"--apply-update \""+job.file.wstring()+L"\" "+std::to_wstring(GetCurrentProcessId()),job.stage);
            Handle process(child.hProcess),thread(child.hThread);
            auto end=GetTickCount64()+10000;
            while(!fs::exists(job.stage/L"helper-ready")&&GetTickCount64()<end&&WaitForSingleObject(process.h,50)==WAIT_TIMEOUT){}
            result=fs::exists(job.stage/L"helper-ready")?0:1;
            if(job.json.GetNamedBoolean(L"cancelTest",false))Sleep(400);
            return true;
        }
        if(count==4&&std::wstring(args[1])==L"--apply-update"){result=1;auto job=ReadJob(args[2]);ApplyJob(job,std::stoul(args[3]));result=0;return true;}
        if(count==3&&std::wstring(args[1])==L"--updated"){
            auto job=ReadJob(args[2]);if(ModulePath()!=job.newExe||UpdateDigest(ModulePath().wstring())!=std::wstring(job.json.GetNamedString(L"digest")))throw std::runtime_error("Updated executable mismatch");
            pendingAck=job.file;
            if(TestJob(job)&&job.json.GetNamedBoolean(L"probe",true)){if(job.json.GetNamedBoolean(L"failStartup",false)){result=1;return true;}WriteUpdateFile(job.stage/L"startup-ok","ok");result=0;return true;}
            return false;
        }
        if(count==1){
            auto updateLock=ModulePath().parent_path()/L"Data"/L"update.lock";
            Handle active(CreateFileW(updateLock.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
            if(active.h==INVALID_HANDLE_VALUE&&GetLastError()==ERROR_SHARING_VIOLATION){MessageBoxW(nullptr,L"更新処理中です。更新が完了してから起動してください。",L"更新中",MB_OK|MB_ICONINFORMATION);result=0;return true;}
            RecoverUpdates(ModulePath().parent_path());
        }
    }catch(const std::exception& e){if(count>=3){try{auto job=ReadJob(args[2]);if(TestJob(job)){JobState(job,L"failed");WriteUpdateFile(job.stage/L"error.txt",e.what());result=1;return true;}}catch(...){}}MessageBoxW(nullptr,winrt::to_hstring(e.what()).c_str(),L"更新処理",MB_OK|MB_ICONERROR);result=1;return count>1;}
    return false;
}
void ConfirmSelfUpdate(){
    if(pendingAck.empty())return;
    if(app.settingsProtected)return;
    auto job=ReadJob(pendingAck);WriteUpdateFile(job.stage/L"startup-ok","ok");pendingAck.clear();
}

namespace {
void RecoverUpdates(const fs::path& root){
    auto updates=root/L"Data"/L"Updates";if(!fs::exists(updates))return;
    SafePath(updates);
    for(auto& entry:fs::directory_iterator(updates)){
        if(!entry.is_directory()||!fs::exists(entry.path()/L"job.json"))continue;
        try{
            auto job=ReadJob(entry.path()/L"job.json");auto state=job.json.GetNamedString(L"state");
            if(state==L"complete"||state==L"cancelled"||state==L"prepared"){
                if(state!=L"complete")OtherInstances(root,GetCurrentProcessId());
                for(auto item:std::vector<std::pair<fs::path,std::wstring>>{{job.stage/job.newExe.filename(),std::wstring(job.json.GetNamedString(L"digest"))},{job.stage/job.oldExe.filename(),std::wstring(job.json.GetNamedString(L"helperDigest",L""))}}){
                    if(!item.second.empty()&&fs::exists(item.first)&&UpdateDigest(item.first.wstring())==item.second){std::error_code error;fs::remove(item.first,error);}
                }
                continue;
            }
            if(state!=L"installing"&&state!=L"starting"&&state!=L"startup-unconfirmed"&&state!=L"failed")continue;
            if(ModulePath()==job.newExe)continue;
            OtherInstances(root,GetCurrentProcessId());
            if(job.json.GetNamedBoolean(L"publishedExe",false)&&fs::exists(job.newExe)&&UpdateDigest(job.newExe.wstring())==std::wstring(job.json.GetNamedString(L"digest")))fs::remove(job.newExe);
            for(auto name:{L"THIRD_PARTY_NOTICES.md",L"libwebp-COPYING.txt",L"libwebp-PATENTS.txt"}){
                auto backup=job.stage/(std::wstring(name)+L".backup"),target=root/name;
                if(fs::exists(backup)&&fs::exists(target)&&fs::exists(job.stage/name)&&UpdateDigest(target.wstring())==UpdateDigest((job.stage/name).wstring()))WriteUpdateFile(target,Bytes(backup));
            }
            JobState(job,L"recovered");
        }catch(...){/* Keep the journal and both versions for diagnosis if recovery is unsafe. */}
    }
}
}

namespace {
void CreateNewerMarkerFixture(const fs::path& source,const fs::path& target,unsigned patch){
    auto image=LoadLibraryExW(source.c_str(),nullptr,LOAD_LIBRARY_AS_DATAFILE|LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if(!image)winrt::throw_last_error();
    WORD language=0;
    EnumResourceLanguagesW(image,RT_VERSION,MAKEINTRESOURCEW(1),
        [](HMODULE,LPCWSTR,LPCWSTR,WORD id,LONG_PTR output)->BOOL{
            *reinterpret_cast<WORD*>(output)=id;return FALSE;
        },reinterpret_cast<LONG_PTR>(&language));
    auto resource=FindResourceExW(image,RT_VERSION,MAKEINTRESOURCEW(1),language);
    auto data=static_cast<const BYTE*>(LockResource(LoadResource(image,resource)));
    auto length=SizeofResource(image,resource);
    std::vector<BYTE> version;
    if(data&&length)version.assign(data,data+length);
    FreeLibrary(image);
    VS_FIXEDFILEINFO* fixed=nullptr;
    UINT size=0;
    if(version.empty()||!VerQueryValueW(version.data(),L"\\",reinterpret_cast<void**>(&fixed),&size)||size<sizeof(*fixed))
        throw std::runtime_error("Missing version fixture resource");
    fixed->dwProductVersionLS=MAKELONG(0,patch);
    fixed->dwFileVersionLS=fixed->dwProductVersionLS;
    fs::copy_file(source,target);
    HANDLE update=BeginUpdateResourceW(target.c_str(),FALSE);
    if(!update)winrt::throw_last_error();
    if(!UpdateResourceW(update,RT_VERSION,MAKEINTRESOURCEW(1),language,version.data(),DWORD(version.size()))){
        auto error=GetLastError();EndUpdateResourceW(update,TRUE);winrt::throw_hresult(HRESULT_FROM_WIN32(error));
    }
    if(!EndUpdateResourceW(update,FALSE))winrt::throw_last_error();
}
bool LaunchWithoutForwarding(const fs::path& exe,const fs::path& root){
    auto child=Launch(exe,L"",root);
    Handle process(child.hProcess),thread(child.hThread);
    struct WindowSearch {DWORD pid;HWND main=nullptr;};
    WindowSearch found{child.dwProcessId};
    auto deadline=GetTickCount64()+15000;
    do{
        EnumWindows([](HWND window,LPARAM context)->BOOL{
            auto& result=*reinterpret_cast<WindowSearch*>(context);
            DWORD owner=0;GetWindowThreadProcessId(window,&owner);
            wchar_t cls[64]{};
            if(owner==result.pid&&IsWindowVisible(window)&&GetClassNameW(window,cls,64)&&wcscmp(cls,L"KuniVRCPhotEditor")==0){
                result.main=window;return FALSE;
            }
            return TRUE;
        },reinterpret_cast<LPARAM>(&found));
        if(found.main){
            PostMessageW(found.main,WM_CLOSE,0,0);
            if(WaitForSingleObject(process.h,15000)==WAIT_OBJECT_0)return true;
            break;
        }
    }while(GetTickCount64()<deadline&&WaitForSingleObject(process.h,50)==WAIT_TIMEOUT);
    if(WaitForSingleObject(process.h,0)==WAIT_TIMEOUT)TerminateProcess(process.h,1);
    return false;
}
}
void RunSelfUpdateTests(const fs::path& folder,std::ostream& report){
    auto check=[&](bool good,const char* text){if(!good)throw std::runtime_error(text);report<<"PASS: "<<text<<std::endl;};
    auto exe=ModulePath();auto version=FileVersion(exe);
    bool sameRefused=false;try{PrepareSelfUpdate(exe);}catch(...){sameRefused=true;}check(sameRefused,"self update refuses the current version");
    check(version==KUNI_VERSION_TEXT,"current executable passes x64, filename, version and license validation");
    auto invalid=folder/L"invalid-update.exe";WriteUpdateFile(invalid,"not a PE");bool rejected=false;
    try{FileVersion(invalid);}catch(...){rejected=true;}
    check(rejected,"invalid update executable is refused");
    auto mismatched=folder/L"KuniVRCPhotEditor_v999.0.0.exe";fs::copy_file(exe,mismatched);
    rejected=false;try{FileVersion(mismatched);}catch(...){rejected=true;}
    check(rejected,"renamed executable with a different embedded version is refused");
    fs::remove(mismatched);
    auto direct=folder/(L"direct-start-"+UpdateId());
    fs::create_directories(direct/L"Data");
    auto chosen=direct/exe.filename();
    fs::copy_file(exe,chosen);
    auto saved=JsonObject::Parse(LR"({"version":4})");
    saved.Insert(L"updateAttemptUtc",JsonValue::CreateNumberValue(double(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count())));
    WriteUpdateFile(direct/L"Data"/L"settings.json",winrt::to_string(saved.Stringify()));
    auto parts=VersionParts(version);
    auto newerVersion=std::to_wstring(parts[0])+L"."+std::to_wstring(parts[1])+L"."+std::to_wstring(parts[2]+1);
    auto newer=direct/(L"KuniVRCPhotEditor_v"+newerVersion+L".exe");
    CreateNewerMarkerFixture(exe,newer,parts[2]+1);
    check(FileVersion(newer)==newerVersion,"forwarding fixture targets a validated newer executable");
    JsonObject forwarding;
    forwarding.Insert(L"file",JsonValue::CreateStringValue(newer.filename().wstring()));
    forwarding.Insert(L"version",JsonValue::CreateStringValue(newerVersion));
    forwarding.Insert(L"digest",JsonValue::CreateStringValue(UpdateDigest(newer.wstring())));
    auto marker=direct/L"Data"/L"current-version.json";
    auto validMarker=winrt::to_string(forwarding.Stringify());
    WriteUpdateFile(marker,validMarker);
    check(LaunchWithoutForwarding(chosen,direct)&&Bytes(marker)==validMarker,
        "normal launch starts the chosen executable with a valid newer marker");
    WriteUpdateFile(marker,"malformed marker");
    check(LaunchWithoutForwarding(chosen,direct)&&Bytes(marker)=="malformed marker",
        "normal launch ignores and preserves an invalid marker");
    for(auto mode:{L"success",L"normal",L"digest",L"existing",L"startup",L"cancel",L"other"}){
        auto root=folder/(L"self-update-"+std::wstring(mode)+UpdateId());auto stage=root/L"Data"/L"Updates"/UpdateId();
        fs::create_directories(stage);
        auto old=root/L"KuniVRCPhotEditor_v0.7.1.exe",target=root/exe.filename();
        fs::copy_file(exe,old);fs::copy_file(exe,stage/old.filename());fs::copy_file(exe,stage/exe.filename());
        WriteUpdateFile(root/L"Data"/L"settings.json",R"({"version":4,"recording":{"version":1,"saveUserIds":true},"ocr":{"version":1,"fps":5,"seconds":10,"showHighPrecision":true}})");
        WriteUpdateFile(root/L"THIRD_PARTY_NOTICES.md","old license");
        ExtractNotices(stage/exe.filename(),stage);
        JsonObject json;
        json.Insert(L"old",JsonValue::CreateStringValue(old.filename().wstring()));
        json.Insert(L"new",JsonValue::CreateStringValue(exe.filename().wstring()));
        json.Insert(L"version",JsonValue::CreateStringValue(version));
        json.Insert(L"digest",JsonValue::CreateStringValue(mode==std::wstring(L"digest")?L"bad":UpdateDigest((stage/exe.filename()).wstring())));
        json.Insert(L"helperDigest",JsonValue::CreateStringValue(UpdateDigest((stage/old.filename()).wstring())));
        json.Insert(L"state",JsonValue::CreateStringValue(L"prepared"));
        json.Insert(L"test",JsonValue::CreateBooleanValue(true));
        json.Insert(L"probe",JsonValue::CreateBooleanValue(mode!=std::wstring(L"normal")));
        json.Insert(L"failStartup",JsonValue::CreateBooleanValue(mode==std::wstring(L"startup")));
        json.Insert(L"cancelTest",JsonValue::CreateBooleanValue(mode==std::wstring(L"cancel")));
        auto file=stage/L"job.json";WriteUpdateFile(file,winrt::to_string(json.Stringify()));
        if(mode==std::wstring(L"existing"))WriteUpdateFile(target,"existing target");
        if(mode==std::wstring(L"normal")){
            auto saved=UpdateJson(root/L"Data"/L"settings.json");saved.Insert(L"updateAttemptUtc",JsonValue::CreateNumberValue(double(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count())));WriteUpdateFile(root/L"Data"/L"settings.json",winrt::to_string(saved.Stringify()));
        }
        auto settings=Bytes(root/L"Data"/L"settings.json");
        PROCESS_INFORMATION held{};
        if(mode==std::wstring(L"other")){
            held=Launch(old,L"--update-test-hold "+std::wstring(1,wchar_t(34))+file.wstring()+wchar_t(34),root);
            auto end=GetTickCount64()+10000;while(!fs::exists(stage/L"hold-ready")&&GetTickCount64()<end)Sleep(50);
            check(fs::exists(stage/L"hold-ready"),"second instance fixture is ready");
        }
        auto parent=Launch(old,L"--update-test-parent \""+file.wstring()+L"\"",root);Handle process(parent.hProcess),thread(parent.hThread);
        check(WaitForSingleObject(process.h,20000)==WAIT_OBJECT_0,"fixture parent finishes");
        auto end=GetTickCount64()+30000;std::wstring state;
        do{Sleep(100);state=UpdateJson(file).GetNamedString(L"state");}while(state!=L"complete"&&state!=L"failed"&&state!=L"cancelled"&&GetTickCount64()<end);
        if(held.hProcess){WriteUpdateFile(stage/L"hold-release","release");check(WaitForSingleObject(held.hProcess,10000)==WAIT_OBJECT_0,"second fixture instance exits");CloseHandle(held.hProcess);CloseHandle(held.hThread);}
        check(state==L"complete"||state==L"failed"||state==L"cancelled","helper reaches a terminal state");
        if(mode==std::wstring(L"normal")){
            auto saved=UpdateJson(root/L"Data"/L"settings.json");check(state==L"complete"&&saved.GetNamedObject(L"recording").GetNamedBoolean(L"saveUserIds")&&saved.GetNamedObject(L"ocr").GetNamedBoolean(L"showHighPrecision"),"real UI startup confirms the update and preserves recording and OCR settings");
            auto journal=UpdateJson(file);DWORD pid=DWORD(journal.GetNamedNumber(L"childPid"));Handle child(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid));
            check(bool(child.h),"confirmed UI process is available");
            wchar_t childPath[32768]{};DWORD size=32768;check(QueryFullProcessImageNameW(child.h,0,childPath,&size)&&fs::path(childPath)==target,"test closes only the installed fixture process");
            EnumWindows([](HWND window,LPARAM data)->BOOL{DWORD owner=0;GetWindowThreadProcessId(window,&owner);if(owner==DWORD(data))PostMessageW(window,WM_CLOSE,0,0);return TRUE;},LPARAM(pid));
            check(WaitForSingleObject(child.h,20000)==WAIT_OBJECT_0,"updated UI shuts down normally");
            continue;
        }
        check(Bytes(root/L"Data"/L"settings.json")==settings&&fs::exists(old),"old executable and all saved settings survive");
        if(mode==std::wstring(L"success")){
            check(state==L"complete"&&fs::exists(stage/L"startup-ok")&&UpdateDigest(target.wstring())==UpdateDigest(exe.wstring()),"helper installs, launches and confirms the new executable");
            check(!fs::exists(root/L"Data"/L"current-version.json"),"successful update does not publish a legacy forwarding marker");
            auto marker=root/L"Data"/L"current-version.json";WriteUpdateFile(marker,"malformed legacy marker");
            auto journal=ReadJob(file);JobState(journal,L"installing");
            RecoverUpdates(root);
            check(!fs::exists(target)&&Bytes(root/L"THIRD_PARTY_NOTICES.md")=="old license","interrupted installation recovers owned files and notices");
            check(Bytes(marker)=="malformed legacy marker"&&UpdateJson(file).GetNamedString(L"state")==L"recovered","legacy marker is preserved and cannot block recovery");
        }else{
            check(state!=L"complete","failure or cancelled exit never reports completion");
            if(mode==std::wstring(L"existing"))check(Bytes(target)=="existing target","existing target is never overwritten");
            else check(!fs::exists(target),"failed update leaves no installed executable");
            check(Bytes(root/L"THIRD_PARTY_NOTICES.md")=="old license","failure preserves the previous license file");
        }
        report<<"INFO: update fixture "<<winrt::to_string(mode)<<" state="<<winrt::to_string(state)<<std::endl;
    }
}

fs::path SelfUpdateDownloadPath(const std::wstring& name){
    if(fs::path(name).filename()!=name||fs::path(name).extension()!=L".exe")throw std::runtime_error("Invalid download filename");
    auto root=ModulePath().parent_path()/L"Data"/L"Updates"/L"Downloads";
    SafePath(root);auto directory=root/UpdateId();fs::create_directories(directory);SafePath(directory);
    return directory/name;
}

bool NormalApplicationLaunch(){
    static bool normal=[]{
        int count=0;auto args=CommandLineToArgvW(GetCommandLineW(),&count);
        bool result=args&&(count<2||wcsncmp(args[1],L"--",2)!=0||(count==3&&wcscmp(args[1],L"--updated")==0));
        if(args)LocalFree(args);return result;
    }();
    return normal;
}
