#define NOMINMAX
#include "BackupManager.h"
#include "OverwriteRecovery.h"
#include "DiskThumbnailCache.h"
#include <map>
#include "ExtendedXmp.h"
#include "ThumbnailCache.h"
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <wrl.h>
#include <shobjidl.h>
#include <fstream>
#include <mutex>
#include <thread>
#include <algorithm>
#include <stdexcept>
namespace fs=std::filesystem;
using namespace winrt::Windows::Data::Json;
namespace {
std::recursive_mutex ledgerMutex;
std::map<fs::path,DiskThumbnailCache*> sharedDisks;
struct Handle { HANDLE value=INVALID_HANDLE_VALUE; ~Handle(){if(value!=INVALID_HANDLE_VALUE)CloseHandle(value);} };
void Check(BOOL ok){if(!ok)winrt::throw_last_error();}
bool Prefix(const std::wstring& s){return s.size()>=3&&_wcsnicmp(s.c_str(),L"AB_",3)==0;}
bool Image(const fs::path& p){auto e=p.extension().wstring();return _wcsicmp(e.c_str(),L".png")==0||_wcsicmp(e.c_str(),L".jpg")==0||_wcsicmp(e.c_str(),L".jpeg")==0||_wcsicmp(e.c_str(),L".webp")==0;}
bool PlainFile(const std::wstring& path){auto attr=GetFileAttributesW(path.c_str());return attr!=INVALID_FILE_ATTRIBUTES && !(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));}
std::wstring Id(){GUID g{};winrt::check_hresult(CoCreateGuid(&g));wchar_t s[40]{};StringFromGUID2(g,s,40);return s;}
std::wstring Hash(const std::string& data){return winrt::to_hstring(XmpMd5(data)).c_str();}
std::string Read(HANDLE file){LARGE_INTEGER size{},zero{};Check(GetFileSizeEx(file,&size));if(size.QuadPart<8||size.QuadPart>256LL*1024*1024)throw std::runtime_error("Backup input limit");Check(SetFilePointerEx(file,zero,nullptr,FILE_BEGIN));std::string data(static_cast<size_t>(size.QuadPart),'\0');DWORD done{};Check(ReadFile(file,data.data(),static_cast<DWORD>(data.size()),&done,nullptr));if(done!=data.size())throw std::runtime_error("Incomplete original read");return data;}
void NewFile(const std::wstring& path,const std::string& data){Handle file;file.value=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);Check(file.value!=INVALID_HANDLE_VALUE);try{DWORD done{};Check(WriteFile(file.value,data.data(),static_cast<DWORD>(data.size()),&done,nullptr));if(done!=data.size())throw std::runtime_error("Incomplete backup write");Check(FlushFileBuffers(file.value));}catch(...){CloseHandle(file.value);file.value=INVALID_HANDLE_VALUE;DeleteFileW(path.c_str());throw;}}
void Rename(HANDLE file,const std::wstring& path){auto full=fs::absolute(path).wstring();std::vector<BYTE> buffer(sizeof(FILE_RENAME_INFO)+full.size()*sizeof(wchar_t));auto info=reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());info->ReplaceIfExists=FALSE;info->RootDirectory=nullptr;info->FileNameLength=static_cast<DWORD>(full.size()*sizeof(wchar_t));memcpy(info->FileName,full.data(),info->FileNameLength);Check(SetFileInformationByHandle(file,FileRenameInfo,info,static_cast<DWORD>(buffer.size())));}
}
std::recursive_mutex& BackupStorageMutex(){return ledgerMutex;}
fs::path BackupStorageFolder(const fs::path& ledger){auto base=ledger.parent_path();if(base.filename()==L"Data")base=base.parent_path();return base/L"autobackup";}
void ConfigureBackupStorage(const fs::path& ledger,DiskThumbnailCache* disk){std::lock_guard<std::recursive_mutex> lock(ledgerMutex);if(disk)sharedDisks[fs::absolute(ledger).lexically_normal()]=disk;else sharedDisks.erase(fs::absolute(ledger).lexically_normal());}
void CheckBackupInventory(const fs::path& ledger){
    std::lock_guard<std::recursive_mutex> lock(ledgerMutex);
    auto entry=sharedDisks.find(fs::absolute(ledger).lexically_normal());
    if(entry==sharedDisks.end())return;
    auto& disk=*entry->second;
    const auto ticket=disk.Ticket();
    if(disk.GetInventory(ticket)==DiskThumbnailCache::Inventory::Preparing)throw BackupCachePending();
    disk.RequireInventory(ticket);
}
uint64_t BackupStorageUsage(const fs::path& ledger){std::lock_guard<std::recursive_mutex> lock(ledgerMutex);auto folder=BackupStorageFolder(ledger);if(!fs::exists(folder))return 0;auto attr=GetFileAttributesW(folder.c_str());if(attr==INVALID_FILE_ATTRIBUTES||!(attr&FILE_ATTRIBUTE_DIRECTORY)||(attr&FILE_ATTRIBUTE_REPARSE_POINT))throw std::runtime_error("Backup storage is redirected");uint64_t total=0;for(auto& e:fs::directory_iterator(folder)){auto a=GetFileAttributesW(e.path().c_str());if(a&FILE_ATTRIBUTE_REPARSE_POINT)throw std::runtime_error("Backup storage contains a link");if(e.is_regular_file())total+=e.file_size();else throw std::runtime_error("Unexpected backup directory");}return total;}
bool TrimBackupStorage(const fs::path& ledger,uint64_t limit,const std::wstring& protect){std::lock_guard<std::recursive_mutex> lock(ledgerMutex);if(BackupStorageUsage(ledger)<=limit)return true;auto pending=overwrite::ReadRecords(ledger);auto entries=ReadBackupLedger(ledger);std::sort(entries.begin(),entries.end(),[](auto& a,auto& b){return a.created!=b.created?a.created<b.created:a.path<b.path;});for(auto i=entries.begin();i!=entries.end()&&BackupStorageUsage(ledger)>limit;){bool valid=false;if(fs::path(i->path).parent_path()==BackupStorageFolder(ledger)&&i->path!=protect&&!overwrite::ProtectsBackup(pending,i->path)&&PlainFile(i->path)){try{valid=MetadataFingerprint(i->path)==i->fingerprint;}catch(...){}}if(valid){if(!RecycleBackup(i->path))return false;i=entries.erase(i);WriteBackupLedger(ledger,entries);}else ++i;}return BackupStorageUsage(ledger)<=limit;}
std::vector<BackupEntry> ReadBackupLedger(const fs::path& ledger){std::lock_guard<std::recursive_mutex> lock(ledgerMutex);if(!fs::exists(ledger))return {};if(fs::file_size(ledger)>4*1024*1024)throw std::runtime_error("Backup ledger limit");std::ifstream in(ledger,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(in)),{});auto json=JsonObject::Parse(winrt::to_hstring(bytes));if(json.GetNamedNumber(L"version")!=1)throw std::runtime_error("Backup ledger version");std::vector<BackupEntry> entries;for(auto item:json.GetNamedArray(L"entries")){auto o=item.GetObject();BackupEntry e;e.path=o.GetNamedString(L"path");e.source=o.GetNamedString(L"source");e.fingerprint=o.GetNamedString(L"fingerprint");e.sourceFingerprint=o.GetNamedString(L"sourceFingerprint",e.fingerprint);e.created=std::stoull(std::wstring(o.GetNamedString(L"created")));entries.push_back(std::move(e));}return entries;}
void WriteBackupLedger(const fs::path& ledger,const std::vector<BackupEntry>& entries){std::lock_guard<std::recursive_mutex> lock(ledgerMutex);JsonObject json;json.Insert(L"version",JsonValue::CreateNumberValue(1));JsonArray list;for(auto& e:entries){JsonObject o;o.Insert(L"path",JsonValue::CreateStringValue(e.path));o.Insert(L"source",JsonValue::CreateStringValue(e.source));o.Insert(L"fingerprint",JsonValue::CreateStringValue(e.fingerprint));o.Insert(L"created",JsonValue::CreateStringValue(std::to_wstring(e.created)));o.Insert(L"sourceFingerprint",JsonValue::CreateStringValue(e.sourceFingerprint.empty()?e.fingerprint:e.sourceFingerprint));list.Append(o);}json.Insert(L"entries",list);auto bytes=winrt::to_string(json.Stringify());if(bytes.size()>4*1024*1024)throw std::runtime_error("Backup ledger limit");auto temp=ledger;temp+=Id()+L".tmp";NewFile(temp.wstring(),bytes);if(!MoveFileExW(temp.c_str(),ledger.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){auto error=GetLastError();DeleteFileW(temp.c_str());winrt::throw_hresult(HRESULT_FROM_WIN32(error));}}
std::vector<BackupCandidate> FindBackups(const std::wstring& folder,const fs::path& ledger){std::vector<BackupEntry> managed;try{managed=ReadBackupLedger(ledger);}catch(...){}std::vector<BackupCandidate> found;std::vector<fs::path> paths;if(!folder.empty()&&fs::is_directory(folder))for(auto& e:fs::directory_iterator(folder))paths.push_back(e.path());auto central=BackupStorageFolder(ledger);BackupStorageUsage(ledger);if(fs::is_directory(central)&&fs::path(folder)!=central)for(auto& e:fs::directory_iterator(central)){auto record=std::find_if(managed.begin(),managed.end(),[&](auto& r){return fs::path(r.path)==e.path();});if(folder.empty()||(record!=managed.end()&&_wcsicmp(fs::path(record->source).parent_path().c_str(),fs::path(folder).c_str())==0))paths.push_back(e.path());}for(auto& path:paths){if(!Prefix(path.filename().wstring())||!Image(path)||!PlainFile(path.wstring()))continue;WIN32_FILE_ATTRIBUTE_DATA data{};if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data))continue;BackupCandidate c;c.path=path.wstring();c.sourceKey=ThumbnailCache::Key(c.path);c.bytes=(static_cast<unsigned long long>(data.nFileSizeHigh)<<32)|data.nFileSizeLow;c.modified=data.ftLastWriteTime;
    auto record=std::find_if(managed.begin(),managed.end(),[&](auto& e){return _wcsicmp(e.path.c_str(),c.path.c_str())==0;});if(record!=managed.end()){c.source=record->source;try{c.managed=MetadataFingerprint(c.path)==record->fingerprint;}catch(...){}}
    found.push_back(std::move(c));}std::sort(found.begin(),found.end(),[](auto& a,auto& b){return a.path<b.path;});return found;}
namespace {
// Refuse a permanent-delete fallback even when the volume cannot recycle an item.
class RecycleSink final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,IFileOperationProgressSink> {
public:
    HRESULT STDMETHODCALLTYPE StartOperations() override{return S_OK;}
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD,IShellItem*,LPCWSTR) override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD,IShellItem*,LPCWSTR,HRESULT,IShellItem*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD,IShellItem*,IShellItem*,LPCWSTR) override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD,IShellItem*,IShellItem*,LPCWSTR,HRESULT,IShellItem*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD,IShellItem*,IShellItem*,LPCWSTR) override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD,IShellItem*,IShellItem*,LPCWSTR,HRESULT,IShellItem*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags,IShellItem*) override{return flags&TSF_DELETE_RECYCLE_IF_POSSIBLE?S_OK:E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD,IShellItem*,HRESULT,IShellItem*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD,IShellItem*,LPCWSTR) override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD,IShellItem*,LPCWSTR,LPCWSTR,DWORD,HRESULT,IShellItem*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT,UINT) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE ResetTimer() override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PauseTimer() override{return S_OK;}
    HRESULT STDMETHODCALLTYPE ResumeTimer() override{return S_OK;}
};
}
static bool RecycleBackupSta(const std::wstring& path, std::wstring* error){if(error)*error=L"ごみ箱へ移動できません。使用中・アクセス権・保存先のごみ箱対応を確認してください。";if(!PlainFile(path)||!Prefix(fs::path(path).filename().wstring())||!Image(path))return false;Microsoft::WRL::ComPtr<IFileOperation> operation;auto hr=CoCreateInstance(CLSID_FileOperation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&operation));if(FAILED(hr))return false;
    hr=operation->SetOperationFlags(FOF_ALLOWUNDO|FOF_NOCONFIRMATION|FOF_NOERRORUI|FOF_SILENT|FOFX_RECYCLEONDELETE|FOFX_EARLYFAILURE);if(FAILED(hr))return false;auto sink=Microsoft::WRL::Make<RecycleSink>();
    Microsoft::WRL::ComPtr<IShellItem> item;hr=SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&item));if(SUCCEEDED(hr))hr=operation->DeleteItem(item.Get(),sink.Get());if(SUCCEEDED(hr))hr=operation->PerformOperations();BOOL aborted=TRUE;if(SUCCEEDED(hr))operation->GetAnyOperationsAborted(&aborted);if(FAILED(hr)&&error){wchar_t code[40]{};swprintf_s(code,L" (HRESULT=0x%08X)",static_cast<unsigned>(hr));*error+=code;}return SUCCEEDED(hr)&&!aborted&&!fs::exists(path);}
bool RecycleBackup(const std::wstring& path, std::wstring* error, const fs::path& ledger){if(!ledger.empty()&&overwrite::ProtectsBackup(overwrite::ReadRecords(ledger),path)){if(error)*error=L"上書き中断記録が使用するバックアップを保全しています。";return false;}APTTYPE type;APTTYPEQUALIFIER qualifier;if(SUCCEEDED(CoGetApartmentType(&type,&qualifier))&&(type==APTTYPE_STA||type==APTTYPE_MAINSTA))return RecycleBackupSta(path, error);bool recycled=false;std::thread shell([&]{auto hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);if(SUCCEEDED(hr)){try{recycled=RecycleBackupSta(path, error);}catch(...){}CoUninitialize();}});shell.join();return recycled;}
std::wstring PruneBackups(const std::wstring& folder,int limit,const fs::path& ledger,const std::vector<std::wstring>& protectedPaths){std::lock_guard<std::recursive_mutex> lock(ledgerMutex);if(limit<1||limit>1000)throw std::runtime_error("Invalid backup limit");auto pending=overwrite::ReadRecords(ledger);auto records=ReadBackupLedger(ledger);std::vector<BackupEntry> candidates;for(auto& e:records)if(_wcsicmp(fs::path(e.source).parent_path().c_str(),fs::path(folder).c_str())==0&&!overwrite::ProtectsBackup(pending,e.path)&&PlainFile(e.path)&&std::none_of(protectedPaths.begin(),protectedPaths.end(),[&](const auto& p){return _wcsicmp(p.c_str(),e.path.c_str())==0;})){try{if(MetadataFingerprint(e.path)==e.fingerprint)candidates.push_back(e);}catch(...){}}
    std::sort(candidates.begin(),candidates.end(),[](auto& a,auto& b){return a.created!=b.created?a.created<b.created:a.path<b.path;});int excess=static_cast<int>(candidates.size())-limit;std::wstring warning;for(auto& e:candidates){if(excess<=0)break;if(RecycleBackup(e.path)){records.erase(std::remove_if(records.begin(),records.end(),[&](auto& r){return r.path==e.path;}),records.end());--excess;}else {warning+=L"バックアップを整理できません。新しい世代は保持します: "+e.path+L"\r\n";break;}}
    WriteBackupLedger(ledger,records);return warning;}
std::wstring SaveMetadataOverwrite(const std::wstring& source, const std::wstring& fingerprint,
    const MetadataEdit& edit, bool backup, int limit, const fs::path& ledger,
    const std::wstring& prepared, const std::wstring& preparedFingerprint, bool deferPrune,
    bool* preservePrepared, OverwriteOrigin origin) {
    std::lock_guard<std::recursive_mutex> guard(ledgerMutex);
    if (limit < 1 || limit > 1000) throw std::runtime_error("Invalid backup limit");
    auto path = fs::absolute(source).lexically_normal();
    auto lock = overwrite::LockImage(path);
    const auto records = overwrite::ReadRecords(ledger);
    overwrite::RequireNoPending(records, path);
    if (backup) CheckBackupInventory(ledger);
    if (!PlainFile(path.wstring())) throw std::runtime_error("Original is missing or is a link");
    if (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_READONLY)
        throw std::runtime_error("Original is read only");

    winrt::file_handle original(CreateFileW(path.c_str(), GENERIC_READ | DELETE, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    Check(bool(original));
    overwrite::Record record;
    record.id = Id();
    record.origin = origin == OverwriteOrigin::Recording ? L"recording" :
        origin == OverwriteOrigin::Batch ? L"batch" : L"single";
    record.journal = overwrite::JournalPath(ledger, record.id);
    record.source = path;
    record.stage = prepared.empty() ? path.parent_path() / (L".Kuni-stage-" + record.id + path.extension().wstring()) :
        fs::absolute(prepared).lexically_normal();
    record.recovery = path.parent_path() / (L".Kuni-recovery-" + record.id + path.extension().wstring());
    const auto namedRecovery = path.parent_path() / (L".Kuni-recovery-" + record.id + L"__" + path.filename().wstring());
    if (namedRecovery.filename().wstring().size() <= 240 && namedRecovery.wstring().size() < MAX_PATH)
        record.recovery = namedRecovery;
    record.originalIdentity = overwrite::FileIdentity(original.get(), true);
    overwrite::RequireNoPending(records, path, record.originalIdentity);
    record.before = Hash(Read(original.get()));
    if (record.before != fingerprint) throw std::runtime_error("Original changed; reload before overwrite");

    bool recorded = false;
    bool installed = false;
    winrt::file_handle staged;
    try {
        if (prepared.empty()) SaveMetadataCopy(path.wstring(), record.stage.wstring(), fingerprint, edit, true);
        staged.attach(CreateFileW(record.stage.c_str(), GENERIC_READ | DELETE | FILE_WRITE_ATTRIBUTES,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        Check(bool(staged));
        record.stagedIdentity = overwrite::FileIdentity(staged.get(), true);
        record.after = Hash(Read(staged.get()));
        if (!prepared.empty() && record.after != preparedFingerprint)
            throw std::runtime_error("Prepared copy changed");
        FILETIME created{};
        Check(GetFileTime(original.get(), &created, nullptr, nullptr));
        Check(SetFileTime(staged.get(), &created, nullptr, nullptr));

        if (backup) {
            SYSTEMTIME now{};
            GetSystemTime(&now);
            wchar_t stamp[40]{};
            swprintf_s(stamp, L"%04u%02u%02uT%02u%02u%02u%03uZ", now.wYear, now.wMonth,
                now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
            auto stem = path.stem().wstring();
            if (stem.size() > 120) stem.resize(120);
            record.backup = fs::absolute(BackupStorageFolder(ledger)) /
                (L"AB_" + stem + L"__" + stamp + L"_" + record.id + path.extension().wstring());
        }
        overwrite::SaveRecord(ledger, record, true);
        recorded = true;
        if (preservePrepared) *preservePrepared = true;

        if (backup) {
            BackupStorageUsage(ledger);
            fs::create_directories(record.backup.parent_path());
            MetadataEdit tag;
            tag.actions[5] = EditAction::Append;
            tag.values[5] = L"【AutoBackup】";
            SaveMetadataCopy(path.wstring(), record.backup.wstring(), fingerprint, tag, true);
            record.backupFingerprint = MetadataFingerprint(record.backup.wstring());
            auto before = InspectEditable(path.wstring());
            auto after = InspectEditable(record.backup.wstring());
            for (size_t i = 0; i < 5; ++i)
                if (before.values[i] != after.values[i]) throw std::runtime_error("Backup metadata verification failed");
            if (after.values[5] != NormalizeTags(before.values[5] + L"\n【AutoBackup】"))
                throw std::runtime_error("Backup tag verification failed");
            auto shared = sharedDisks.find(fs::absolute(ledger).lexically_normal());
            const auto bytes = fs::file_size(record.backup);
            if (shared != sharedDisks.end()) {
                if (!shared->second->EnsureBackupSpace(record.backup.wstring()))
                    throw std::runtime_error("Backup exceeds shared disk capacity; increase cache limit");
            } else if (bytes > 512ull * 1024 * 1024 ||
                !TrimBackupStorage(ledger, 512ull * 1024 * 1024, record.backup.wstring())) {
                throw std::runtime_error("Backup capacity exceeded");
            }
            FILETIME time{};
            GetSystemTimeAsFileTime(&time);
            auto entries = ReadBackupLedger(ledger);
            entries.push_back({record.backup.wstring(), path.wstring(), record.backupFingerprint,
                (static_cast<unsigned long long>(time.dwHighDateTime) << 32) | time.dwLowDateTime, fingerprint});
            WriteBackupLedger(ledger, entries);
            overwrite::SaveRecord(ledger, record, false);
        }

        // Publish by the same handles that were verified. Neither rename replaces a competing file.
#ifdef KUNI_ENABLE_TESTS
        overwrite::InterruptForTest(3);
#endif
        Rename(original.get(), record.recovery.wstring());
#ifdef KUNI_ENABLE_TESTS
        overwrite::InterruptForTest(1);
#endif
        Rename(staged.get(), path.wstring());
#ifdef KUNI_ENABLE_TESTS
        overwrite::InterruptForTest(2);
#endif
        {
            winrt::file_handle published(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            Check(bool(published));
            if (overwrite::FileIdentity(published.get(), true) != record.stagedIdentity ||
                Hash(Read(staged.get())) != record.after)
                throw std::runtime_error("上書き後の画像を照合できません。");
        }
        installed = true;
        record.installed = true;
        overwrite::SaveRecord(ledger, record, false);

        FILE_DISPOSITION_INFO dispose{TRUE};
        Check(SetFileInformationByHandle(original.get(), FileDispositionInfo, &dispose, sizeof(dispose)));
        original.close();
        const auto flags = GetFileAttributesW(record.recovery.c_str());
        if (flags != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND)
            throw std::runtime_error("復旧用原本の片付けを確認できません。");
        overwrite::RemoveCompletedRecord(record.journal);
    } catch (...) {
        const auto failure = std::current_exception();
        if (!recorded) std::rethrow_exception(failure);
        std::wstring notice = L"［設定］→［保存・バックアップ］→［上書き中断の確認…］で保全したファイルを確認してください。\r\n";
        notice += record.journal.wstring();
        try { std::rethrow_exception(failure); }
        catch (const winrt::hresult_error& error) { notice += L"\r\n" + std::wstring(error.message()); }
        catch (const std::exception& error) { notice += L"\r\n" + std::wstring(winrt::to_hstring(error.what())); }
        catch (...) {}
        if (installed) return L"保存後の確認が必要です。\r\n" + notice;
        throw overwrite::Interrupted(winrt::to_string(notice));
    }

    if (deferPrune) return L"";
    try { return backup ? PruneBackups(path.parent_path().wstring(), limit, ledger) : L""; }
    catch (...) { return L"保存完了。バックアップ管理記録または上限整理を確認してください。"; }
}

std::wstring MigrateBackups(const fs::path& ledger){std::lock_guard<std::recursive_mutex> lock(ledgerMutex);CheckBackupInventory(ledger);auto pending=overwrite::ReadRecords(ledger);auto initial=ReadBackupLedger(ledger);auto folder=BackupStorageFolder(ledger);BackupStorageUsage(ledger);fs::create_directories(folder);size_t moved=0,failed=0;for(auto& old:initial){if(fs::path(old.path).parent_path()==folder)continue;if(overwrite::ProtectsBackup(pending,old.path)){++failed;continue;}fs::path target;bool recorded=false;try{if(!PlainFile(old.path)||MetadataFingerprint(old.path)!=old.fingerprint){++failed;continue;}target=folder/(fs::path(old.path).stem().wstring()+L"_"+Id()+fs::path(old.path).extension().wstring());Check(CopyFileW(old.path.c_str(),target.c_str(),TRUE));if(MetadataFingerprint(target.wstring())!=old.fingerprint)throw std::runtime_error("Migration verification failed");auto shared=sharedDisks.find(fs::absolute(ledger).lexically_normal());if(shared!=sharedDisks.end()){if(!shared->second->EnsureBackupSpace(target.wstring()))throw std::runtime_error("Backup migration capacity");}else if(fs::file_size(target)>512ull*1024*1024||!TrimBackupStorage(ledger,512ull*1024*1024,target.wstring()))throw std::runtime_error("Backup migration capacity");auto records=ReadBackupLedger(ledger);auto current=std::find_if(records.begin(),records.end(),[&](auto& e){return e.path==old.path&&e.fingerprint==old.fingerprint;});if(current==records.end()||MetadataFingerprint(old.path)!=old.fingerprint)throw std::runtime_error("Backup migration source changed");current->path=target.wstring();WriteBackupLedger(ledger,records);recorded=true;++moved;if(!RecycleBackup(old.path))++failed;}catch(...){if(!recorded&&!target.empty())DeleteFileW(target.c_str());++failed;}}return L"移行: "+std::to_wstring(moved)+L"件 / 未移行・旧ファイル整理保留: "+std::to_wstring(failed)+L"件";}
