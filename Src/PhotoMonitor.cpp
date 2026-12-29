#include "ViewerRuntime.h"
#include "SelfUpdate.h"
#include "V048Features.h"
#include "Stage3.h"
#include "OcrRuntime.h"
#include <tlhelp32.h>
#include <map>
#include <set>
#include <chrono>
#include <regex>
#include <winsqlite/winsqlite3.h>
#include <string_view>
namespace stage3 {
namespace { const std::wregex photoHintPattern(LR"(^VRChat[_-]([0-9]{4}-[0-9]{2}-[0-9]{2})[_-]([0-9]{2}-[0-9]{2}-[0-9]{2})(\.[0-9]{1,7})_[0-9]+x[0-9]+\.(png|jpg|jpeg)$)",std::regex::icase); }
std::filesystem::path LatestLog(const std::filesystem::path& folder){
    if(!fs::is_directory(folder))return {};Time latest=0;fs::path selected;bool duplicate=false;
    static const std::wregex pattern(LR"(^output_log_([0-9]{4})([-_])([0-9]{2})\2([0-9]{2})([-_])([0-9]{2})-([0-9]{2})-([0-9]{2})\.txt$)");
    for(auto& file:fs::directory_iterator(folder)){if(!file.is_regular_file())continue;auto name=file.path().filename().wstring();std::wsmatch m;if(!std::regex_match(name,m,pattern))continue;if((m[2]==L"-"&&m[5]!=L"_")||(m[2]==L"_"&&m[5]!=L"-"))continue;
        auto time=ParseTime(m[1].str()+L"-"+m[3].str()+L"-"+m[4].str()+L" "+m[6].str()+L":"+m[7].str()+L":"+m[8].str());if(time>latest){latest=time;selected=file.path();duplicate=false;}else if(time&&time==latest)duplicate=true;
    }
    if(duplicate)throw std::runtime_error("Latest session log is ambiguous");return selected;
}
namespace {
std::mutex mutex;std::condition_variable wake;std::thread thread;bool stop=false,running=false,recordingOcr=false;std::wstring state=L"停止";std::vector<Item> items;
bool recordingVrchatPresent=false,journalBlocked=false;
struct Pending {Item item;std::wstring logPath;Time detected=0,retryAt=0;std::wstring revision,session;int stable=0;bool slotKnown=false,followup=false,ocrSubmitted=false;Time photoStamp=0;std::wstring slotInstance;};
bool Within(const std::wstring& folder,const std::wstring& path){if(folder.empty())return false;auto r=fs::path(path).lexically_normal().lexically_relative(fs::path(folder).lexically_normal());return !r.empty()&&*r.begin()!=L".."&&!r.is_absolute();}
fs::path testDataRoot;bool monitorDialogOpen=false,manualStopped=false,autoManaged=false;DWORD autoProcess=0;ULONGLONG autoChecked=0;
fs::path JournalLocation(const fs::path& base);
fs::path JournalDataDirectory(const fs::path& base);
fs::path MonitorDataRoot(){return testDataRoot.empty()?AppDirectory():testDataRoot;}
fs::path Data(const wchar_t* name){
    auto folder=MonitorDataRoot();
    if(wcscmp(name,L"stage3-settings.json")==0)return folder/name;
    if(wcscmp(name,L"stage3-journal.json")==0)return JournalLocation(folder);
    return AppDataFile(folder,name);
}
void AtomicBytes(const fs::path& path,const std::string& bytes){auto temp=path;temp+=L".tmp";{std::ofstream out(temp,std::ios::binary|std::ios::trunc);out.write(bytes.data(),bytes.size());out.flush();if(!out)throw std::runtime_error("Stage3 record write failed");}HANDLE flushed=CreateFileW(temp.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(flushed==INVALID_HANDLE_VALUE)winrt::throw_last_error();auto ok=FlushFileBuffers(flushed);auto code=GetLastError();CloseHandle(flushed);if(!ok)winrt::throw_hresult(HRESULT_FROM_WIN32(code));if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))winrt::throw_last_error();}
void AtomicJson(const fs::path& path,const JsonObject& value){AtomicBytes(path,winrt::to_string(value.Stringify()));}
Config LoadConfig(){Config c;wchar_t folder[32768]{};auto count=ExpandEnvironmentStringsW(L"%AppData%\\..\\LocalLow\\VRChat\\VRChat",folder,32768);if(count&&count<=32768)c.logFolder=fs::path(folder).lexically_normal().wstring();PWSTR pictures{};if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures,0,nullptr,&pictures))){c.photoFolder=(fs::path(pictures)/L"VRChat").wstring();CoTaskMemFree(pictures);}auto folderPath=Data(L"stage3-settings.json").parent_path();bool legacy=false;auto bytes=ReadSettingsSection(folderPath,L"recording",L"stage3-settings.json",legacy);if(bytes.empty())return c;auto o=JsonObject::Parse(winrt::to_hstring(bytes));if(o.GetNamedNumber(L"version")!=1)throw std::runtime_error("recording settings version");auto savedLog=o.GetNamedString(L"logFolder",L"");auto savedPhotos=o.GetNamedString(L"photoFolder",L"");if(!savedLog.empty())c.logFolder=savedLog;if(!savedPhotos.empty())c.photoFolder=savedPhotos;c.outputFolder=o.GetNamedString(L"outputFolder",L"");c.selectedLog=o.GetNamedString(L"selectedLog",L"");c.autoRecord=o.GetNamedBoolean(L"autoRecord",false);c.autoStart=false; // Legacy auto-start is intentionally not migrated.
c.mdbAutomatic=o.GetNamedBoolean(L"mdbAutomatic",true);c.saveUserIds=o.GetNamedBoolean(L"saveUserIds",false);c.saveGroupIds=o.GetNamedBoolean(L"saveGroupIds",true);c.steamFolder=o.GetNamedString(L"steamFolder",L"");auto pid=o.GetNamedNumber(L"processId",0);if(!std::isfinite(pid)||pid<0||pid>MAXDWORD||std::floor(pid)!=pid)throw std::runtime_error("Invalid process ID");c.processId=static_cast<DWORD>(pid);if(legacy)WriteSettingsSection(folderPath,L"recording",bytes,L"stage3-settings.json");return c;}
std::string SerializeConfig(const Config& c){JsonObject o;o.Insert(L"version",JsonValue::CreateNumberValue(1));o.Insert(L"logFolder",JsonValue::CreateStringValue(c.logFolder));o.Insert(L"photoFolder",JsonValue::CreateStringValue(c.photoFolder));o.Insert(L"outputFolder",JsonValue::CreateStringValue(c.outputFolder));o.Insert(L"selectedLog",JsonValue::CreateStringValue(c.selectedLog));o.Insert(L"processId",JsonValue::CreateNumberValue(c.processId));o.Insert(L"autoRecord",JsonValue::CreateBooleanValue(c.autoRecord));o.Insert(L"steamFolder",JsonValue::CreateStringValue(c.steamFolder));o.Insert(L"mdbAutomatic",JsonValue::CreateBooleanValue(c.mdbAutomatic));o.Insert(L"saveUserIds",JsonValue::CreateBooleanValue(c.saveUserIds));o.Insert(L"saveGroupIds",JsonValue::CreateBooleanValue(c.saveGroupIds));return winrt::to_string(o.Stringify());}
void SaveConfig(const Config& c){WriteSettingsSection(Data(L"stage3-settings.json").parent_path(),L"recording",SerializeConfig(c),L"stage3-settings.json");}
std::set<std::wstring> Photos(const std::wstring& folder){std::set<std::wstring> found;for(fs::recursive_directory_iterator it(folder),end;it!=end;++it){auto attr=GetFileAttributesW(it->path().c_str());if(attr==INVALID_FILE_ATTRIBUTES)continue;if(attr&FILE_ATTRIBUTE_REPARSE_POINT){if(it->is_directory())it.disable_recursion_pending();continue;}if(!it->is_regular_file())continue;if(it->path().filename().wstring().size()>=3&&_wcsnicmp(it->path().filename().c_str(),L"AB_",3)==0)continue;auto ext=it->path().extension().wstring();if(Same(ext,L".png")||Same(ext,L".jpg")||Same(ext,L".jpeg")||Same(ext,L".webp")){found.insert(it->path().wstring());if(found.size()>20000)throw std::runtime_error("Photo monitoring limit: 20000 files");}}return found;}
std::function<std::vector<DWORD>()> processFixture;
std::vector<DWORD> Processes(){if(processFixture)return processFixture();std::vector<DWORD> ids;HANDLE h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(h==INVALID_HANDLE_VALUE)return ids;PROCESSENTRY32W p{sizeof(p)};if(Process32FirstW(h,&p))do{if(_wcsicmp(p.szExeFile,L"VRChat.exe")==0)ids.push_back(p.th32ProcessID);}while(Process32NextW(h,&p));CloseHandle(h);return ids;}
std::string EncodeJournalRow(const Pending& p){
    JsonObject e;
    e.Insert(L"slotKnown",JsonValue::CreateBooleanValue(p.slotKnown));
    e.Insert(L"followup",JsonValue::CreateBooleanValue(p.followup));
    e.Insert(L"photoStamp",JsonValue::CreateStringValue(std::to_wstring(p.photoStamp)));
    e.Insert(L"slotInstance",JsonValue::CreateStringValue(p.slotInstance));
    e.Insert(L"path",JsonValue::CreateStringValue(p.item.path));
    e.Insert(L"state",JsonValue::CreateStringValue(p.item.state));
    e.Insert(L"reason",JsonValue::CreateStringValue(p.item.reason));
    e.Insert(L"output",JsonValue::CreateStringValue(p.item.output));
    e.Insert(L"session",JsonValue::CreateStringValue(p.session));
    e.Insert(L"logPath",JsonValue::CreateStringValue(p.logPath));
    e.Insert(L"retryAt",JsonValue::CreateStringValue(std::to_wstring(p.retryAt)));
    e.Insert(L"detected",JsonValue::CreateStringValue(std::to_wstring(p.detected)));
    e.Insert(L"revision",JsonValue::CreateStringValue(p.revision));
    return winrt::to_string(e.Stringify());
}
Pending DecodeJournalRow(const std::string& bytes){
    auto o=JsonObject::Parse(winrt::to_hstring(bytes));
    auto time=[](winrt::hstring text){
        std::wstring value(text);
        size_t length=0;auto parsed=std::stoll(value,&length);
        if(length!=value.size())throw std::runtime_error("Invalid journal timestamp");
        return parsed;
    };
    Pending p;
    p.slotKnown=o.GetNamedBoolean(L"slotKnown",false);
    p.followup=o.GetNamedBoolean(L"followup",false);
    p.photoStamp=time(o.GetNamedString(L"photoStamp",L"0"));
    p.slotInstance=o.GetNamedString(L"slotInstance",L"");
    p.item.path=o.GetNamedString(L"path");
    p.item.state=o.GetNamedString(L"state");
    if(p.item.state!=L"待機"&&p.item.state!=L"保留"&&p.item.state!=L"失敗"&&p.item.state!=L"完了"&&p.item.state!=L"対象外")
        throw std::runtime_error("Unknown journal item state");
    p.item.reason=o.GetNamedString(L"reason");
    p.item.output=o.GetNamedString(L"output");
    p.session=o.GetNamedString(L"session");
    p.logPath=o.GetNamedString(L"logPath",L"");
    p.detected=time(o.GetNamedString(L"detected"));
    p.retryAt=time(o.GetNamedString(L"retryAt",o.GetNamedString(L"detected")));
    p.revision=o.GetNamedString(L"revision");
    return p;
}
#include "PhotoJournal.inl"
void Publish(const std::wstring& text,const std::map<std::wstring,Pending>& pending){std::vector<Item> next;next.reserve(pending.size());for(auto& pair:pending)next.push_back(pair.second.item);std::lock_guard<std::mutex> lock(mutex);state=text;items=std::move(next);if(app.window)PostMessageW(app.window,WM_APP+3,0,0);}
void Monitor(Config config,bool synthetic=false){
    auto initialized=RoInitialize(RO_INIT_MULTITHREADED);std::map<std::wstring,Pending> pending;JournalState journal;auto persist=[&](bool force=false){
        try{Journal(pending,&journal,force);}
        catch(const JournalFailure&){throw;}
        catch(const std::exception& error){throw JournalFailure(std::string("Cannot save journal: ")+error.what());}
        catch(const winrt::hresult_error& error){throw JournalFailure("Cannot save journal: "+winrt::to_string(error.message()));}
    };
    try{
        winrt::check_hresult(initialized);
        auto lockPath=JournalDataDirectory(MonitorDataRoot())/L"stage3-journal.lock";
        CheckJournalPath(lockPath);
        JournalHandle journalLock;
        journalLock.value=CreateFileW(lockPath.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,0,nullptr);
        if(journalLock.value==INVALID_HANDLE_VALUE)throw JournalFailure("Journal is in use or its lock cannot be opened");
        JournalArchive archive(Data(L"stage3-journal.json"));
        if(fs::exists(archive.path))archive.Open();
        if(!synthetic&&config.ocrEnabled)person_ocr::LoadSettings(Data(L"ocr-settings.json").parent_path());pending=Restore();person_ocr::BurstGate burstGate;std::vector<const Pending*> prior;for(auto& pair:pending)if(pair.second.slotKnown)prior.push_back(&pair.second);std::sort(prior.begin(),prior.end(),[](auto a,auto b){return a->photoStamp<b->photoStamp;});for(auto p:prior)burstGate.Followup(p->session+L"|"+p->slotInstance,p->photoStamp,person_ocr::GetSettings().seconds);
        if(config.ocrEnabled&&(!synthetic||!config.steamFolder.empty())){person_ocr::Start(synthetic?nullptr:app.window);}bool samePhotoFolder=!config.steamFolder.empty()&&Same(NormalizeFolderAddress(config.photoFolder),NormalizeFolderAddress(config.steamFolder));auto ScanPhotos=[&]{auto found=Photos(config.photoFolder);if(!config.steamFolder.empty()&&!samePhotoFolder){auto extra=Photos(config.steamFolder);found.insert(extra.begin(),extra.end());}return found;};auto baseline=ScanPhotos();std::map<std::wstring,LogMonitor> logs;std::wstring selected;DWORD process=0;bool clockInvalid=false;Time previousWall=Now();ULONGLONG previousMono=GetTickCount64();
        for(;;){ {std::lock_guard<std::mutex> lock(mutex);if(stop)break;}
            Time now=Now();auto monotonic=GetTickCount64();if(std::abs((now-previousWall)-static_cast<Time>(monotonic-previousMono))>2000){clockInvalid=true;for(auto& entry:logs)entry.second.timeline.Invalidate();for(auto& pair:pending)if(pair.second.item.state==L"待機"){pair.second.item.state=L"保留";pair.second.item.reason=L"システム時刻変更：時刻対応を無効化";}persist();}previousWall=now;previousMono=monotonic;
            auto allProcesses=Processes();auto processes=synthetic?std::vector<DWORD>{123}:allProcesses;if(config.processId)processes.erase(std::remove_if(processes.begin(),processes.end(),[&](auto id){return id!=config.processId;}),processes.end());bool observing=false;std::wstring message;std::wstring pids;for(auto id:allProcesses)pids+=std::to_wstring(id)+L" ";
            {std::lock_guard<std::mutex> lock(mutex);recordingVrchatPresent=!synthetic&&processes.size()==1;}
            if(processes.empty()){message=L"VRChat起動待ち（取得済み写真は処理可能）";}
            else if(processes.size()!=1){message=L"複数VRChatセッション：自動選択できません。対象PIDを指定しログを選び直してください";}
            else{process=processes[0];observing=true;message=L"ログ・写真監視中";}
            try{
                auto latest=synthetic&&!config.selectedLog.empty()?fs::path(config.selectedLog):LatestLog(config.logFolder);
                if(latest.empty()){observing=false;message=L"最新セッションログ待ち";}
                else {
                    if(selected!=latest.wstring()){selected=latest.wstring();logs.try_emplace(selected);}
                    logs[selected].Read(selected);
                    // Keep old session timelines while their photos await delayed events.
                    for(auto& pair:pending){auto& p=pair.second;if(p.item.state==L"待機"&&!p.logPath.empty()&&p.logPath!=selected){try{logs[p.logPath].Read(p.logPath);}catch(...){p.item.reason=L"元セッションログを読取りできません";}}}
                    if(!synthetic&&process){HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,process);FILETIME created{},exit{},kernel{},user{};bool valid=h&&GetProcessTimes(h,&created,&exit,&kernel,&user);if(h)CloseHandle(h);WIN32_FILE_ATTRIBUTE_DATA info{};if(!valid||!GetFileAttributesExW(selected.c_str(),GetFileExInfoStandard,&info)||CompareFileTime(&info.ftCreationTime,&created)<0){observing=false;message=L"最新ログとVRChatプロセスの対応待ち／不明";}}
                    if(!synthetic&&allProcesses.size()>1){observing=false;message=L"複数VRChat：最新ログと対象PIDの対応不明のため保留";}
                }
            }catch(const std::exception& e){message=L"ログ未取得・無効："+std::wstring(winrt::to_hstring(e.what()).c_str());observing=false;}catch(...){message=L"ログ未取得・無効";observing=false;}
            if(clockInvalid){observing=false;message=L"時刻対応無効：監視を停止・再開始して再同期してください";}
            if(config.ocrEnabled&&(!synthetic||!config.steamFolder.empty())){auto snapshot=observing&&!selected.empty()?logs[selected].timeline.At(now):Snapshot{};person_ocr::Context(synthetic?GetCurrentProcessId():process,observing&&!selected.empty()?logs[selected].Session():L"",snapshot.instance,snapshot.members);}
            if(observing){auto current=ScanPhotos();for(auto& path:current)if(baseline.insert(path).second&&!pending.count(path)&&!archive.Contains(path)){Pending p;p.item.path=path;p.item.state=L"待機";p.item.reason=L"書込み安定・遅延ログ待ち";p.detected=now;p.retryAt=now;p.logPath=selected;p.session=logs[selected].Session();pending.emplace(path,std::move(p));}persist();}
            bool changed=false;
            // Reserve first/follow-up slots before waiting for file stability or OCR.
            std::vector<Pending*> unclassified;for(auto& pair:pending){auto& p=pair.second;if(p.item.state!=L"待機"||p.slotKnown||p.logPath.empty())continue;auto& source=logs[p.logPath];auto times=source.timeline.PhotoTimes(p.item.path);if(times.size()!=1){if(!config.steamFolder.empty()&&Within(config.steamFolder,fs::path(p.item.path).parent_path().wstring())){if(now-p.detected<config.graceSeconds*1000LL)continue;try{if(!InspectEditable(p.item.path).values[0].empty())continue;}catch(...){continue;}auto d=CorrelateSteam(p.item.path,p.detected,source);if(d.ready)times.push_back(d.record.reference);}if(times.size()!=1)continue;}p.photoStamp=times[0];std::wsmatch stamp;auto filename=fs::path(p.item.path).filename().wstring();if(std::regex_match(filename,stamp,photoHintPattern)){auto hint=ParseTime(stamp[1].str()+L" "+stamp[2].str()+stamp[3].str());if(hint&&std::abs(hint-times[0])<=5000)p.photoStamp=hint;}p.slotInstance=source.timeline.At(p.photoStamp).instance;if(!p.slotInstance.empty())unclassified.push_back(&p);}
            std::sort(unclassified.begin(),unclassified.end(),[](auto a,auto b){return a->photoStamp<b->photoStamp||(a->photoStamp==b->photoStamp&&a->item.path<b->item.path);});for(auto p:unclassified){p->followup=burstGate.Followup(p->session+L"|"+p->slotInstance,p->photoStamp,person_ocr::GetSettings().seconds);p->slotKnown=true;changed=true;}
            for(auto& pair:pending){auto& p=pair.second;if(p.item.state!=L"待機")continue;
                // Pin frames as soon as a reliable capture timestamp exists, before stability grace.
                if(config.ocrEnabled&&p.slotKnown&&!p.followup&&!p.ocrSubmitted){auto snapshot=logs[p.logPath].timeline.At(p.photoStamp);if(!snapshot.ambiguous&&snapshot.instance==p.slotInstance){Record record;record.reference=p.photoStamp;record.session=p.session;record.instance=p.slotInstance;record.members=snapshot.members;p.ocrSubmitted=(logs[p.logPath].timeline.PhotoTimes(p.item.path).empty()&&!config.steamFolder.empty()&&Within(config.steamFolder,fs::path(p.item.path).parent_path().wstring()))?person_ocr::SubmitImage(p.item.path,record,logs[p.logPath].timeline):person_ocr::Submit(p.item.path,record,logs[p.logPath].timeline);}}
                try{auto relative=fs::path(p.item.path).lexically_relative(fs::path(config.photoFolder));bool steamInput=!config.steamFolder.empty()&&Within(config.steamFolder,fs::path(p.item.path).parent_path().wstring());if((relative.empty()||*relative.begin()==L"..")&&!steamInput){p.item.state=L"保留";p.item.reason=L"監視入力外の復旧項目";changed=true;continue;}
                    if(p.logPath.empty()||!SameFolderAddress(fs::path(p.logPath).parent_path().wstring(),config.logFolder)){p.item.state=L"保留";p.item.reason=L"元ログ不明／設定外の復旧項目";changed=true;continue;}
                    auto& log=logs[p.logPath];if(p.session!=log.Session()){p.item.state=L"保留";p.item.reason=L"セッション変更：一覧を転用しません";changed=true;continue;}
                    auto key=ThumbnailCache::Key(p.item.path);
                    if(!p.item.output.empty()&&key!=p.revision){
                        p.item.state=L"保留";p.item.reason=L"保存開始後の画像が変化：記録結果を確認してください";changed=true;continue;
                    }
                    if(key!=p.revision){if(p.stable>=2){p.item.state=L"保留";p.item.reason=L"安定確認後に外部変更を検出";changed=true;continue;}p.revision=key;p.stable=0;}else ++p.stable;
                    if(now-p.retryAt>config.retrySeconds*1000LL){person_ocr::Forget(p.item.path);p.item.state=L"保留";p.item.reason=L"書込み・ログ・時刻照合の期限超過："+p.item.reason;changed=true;continue;}
                    if(p.stable<2||now-p.detected<config.graceSeconds*1000LL)continue;
                    auto extension=fs::path(p.item.path).extension().wstring();if(Same(extension,L".webp")){p.item.state=L"対象外";p.item.reason=L"Stage3A自動保存はPNG/JPEGのみ";changed=true;continue;}
                    if(!config.autoRecord){p.item.state=L"保留";p.item.reason=L"メタデータ自動記録OFF";changed=true;continue;}
                    const auto ledger=Data(L"backups.json");
                    CheckBackupInventory(ledger);
                    auto editable=InspectEditable(p.item.path);auto decision=Correlate(p.item.path,editable.values[0],editable.values[3],p.detected,log);if(!decision.ready&&steamInput&&log.timeline.PhotoTimes(p.item.path).empty()&&editable.values[0].empty())decision=CorrelateSteam(p.item.path,p.detected,log);if(!decision.ready){p.item.reason=decision.reason;continue;}
                    if(!config.ocrEnabled){decision.record.candidateStatus=L"not-observed";decision.record.candidateReason=L"OCR無効：ログ情報のみ記録";}
                    else if(p.followup){decision.record.candidateStatus=L"skipped-burst";decision.record.candidateReason=L"連写の後続写真：同室者のみ記録";}
                    else if(p.slotKnown&&p.slotInstance==decision.record.instance){if(!p.ocrSubmitted){if(!(steamInput&&log.timeline.PhotoTimes(p.item.path).empty()?person_ocr::SubmitImage(p.item.path,decision.record,log.timeline):person_ocr::Submit(p.item.path,decision.record,log.timeline))){p.item.reason=L"OCR待ち行列待機";continue;}p.ocrSubmitted=true;}if(!person_ocr::Poll(p.item.path,decision.record)){p.item.reason=L"撮影前フレームをOCR処理中";continue;}}
                    else {decision.record.candidateReason=L"撮影時インスタンスと連写判定が不整合";}
                    if(key!=ThumbnailCache::Key(p.item.path))continue;
                    {std::lock_guard<std::mutex> lock(mutex);if(stop)break;}
                    const bool hadIntent=!p.item.output.empty();
                    p.item.output=p.item.path;
                    // Persist intent before the existing verified backup-and-replace transaction.
                    p.item.reason=L"バックアップ作成・上書き保存待ち";persist(true);
                    auto edit=BuildAutomaticEdit(editable,decision.record,config);
                    std::wstring warning;
                    try{
                        warning=SaveMetadataOverwrite(p.item.path,editable.fingerprint,edit,true,config.backupLimit,ledger);
                    }catch(const BackupCachePending& e){
                        if(!hadIntent)p.item.output.clear();
                        p.item.reason=winrt::to_hstring(e.what()).c_str();
                        persist(true);
                        continue;
                    }
                    person_ocr::Forget(p.item.path);p.item.state=L"完了";p.item.reason=std::wstring(L"AB_バックアップを作成し、撮影画像へ参加者情報を保存（被写体確定ではありません）")+(decision.record.timeSource==L"screenshot-filename"?L"／日時はファイル名から推測":L"")+warning;changed=true;
                }catch(const JournalFailure&){throw;}catch(const std::exception& e){p.item.reason=winrt::to_hstring(e.what()).c_str();if(now-p.retryAt>config.retrySeconds*1000LL){p.item.state=L"失敗";changed=true;}}
                catch(const winrt::hresult_error& e){p.item.reason=ErrorText(e.code());if(now-p.retryAt>config.retrySeconds*1000LL){p.item.state=L"失敗";changed=true;}}
            }
            for(auto it=logs.begin();it!=logs.end();){bool needed=it->first==selected||std::any_of(pending.begin(),pending.end(),[&](const auto& pair){return pair.second.item.state==L"待機"&&pair.second.logPath==it->first;});if(!needed)it=logs.erase(it);else ++it;}
            if(changed)persist();if(!selected.empty()&&logs[selected].invalid)message+=L"（ログ部分取得・形式不明あり）";Publish(message+(pids.empty()?L"":L" | VRChat PID: "+pids),pending);
            std::unique_lock<std::mutex> lock(mutex);wake.wait_for(lock,std::chrono::seconds(1),[]{return stop;});if(stop)break;
        }
    for(auto& pair:pending)if(pair.second.item.state==L"待機"){pair.second.item.state=L"保留";pair.second.item.reason=L"記録停止：未開始項目を保全";}persist(true);
    }catch(const JournalFailure& error){
        {std::lock_guard<std::mutex> lock(mutex);journalBlocked=true;}
        Publish(L"監視失敗：ジャーナルを確認し、記録開始で再試行してください。"+
            std::wstring(winrt::to_hstring(error.what()).c_str()),pending);
    }catch(const std::exception& e){Publish(L"監視失敗："+std::wstring(winrt::to_hstring(e.what()).c_str()),pending);}catch(...){Publish(L"監視失敗：設定・記録・アクセス権を確認してください",pending);}
    if(config.ocrEnabled&&(!synthetic||!config.steamFolder.empty()))person_ocr::Stop();
    {std::lock_guard<std::mutex> lock(mutex);running=false;recordingOcr=false;if(state.find(L"失敗")==state.npos)state=L"停止";}if(app.window)PostMessageW(app.window,WM_APP+3,0,0);if(SUCCEEDED(initialized))RoUninitialize();
}
void Start(const Config& c){Shutdown();if(c.logFolder.empty()||!fs::is_directory(c.photoFolder))throw std::runtime_error("Select log path and an existing photo folder");SaveConfig(c);{std::lock_guard<std::mutex> lock(mutex);stop=false;running=true;journalBlocked=false;recordingVrchatPresent=false;state=L"記録開始：基準一覧とログを読込み中";}auto activeConfig=c;activeConfig.ocrEnabled=app.residentOcr;{std::lock_guard<std::mutex> lock(mutex);recordingOcr=activeConfig.ocrEnabled;}activeConfig.autoRecord=true;activeConfig.backupLimit=app.backupLimit;try{thread=std::thread(Monitor,activeConfig,false);}catch(...){std::lock_guard<std::mutex> lock(mutex);running=false;recordingOcr=false;throw;}}
struct DialogState {bool fixture=false,fixtureOk=false;std::function<void(HWND)> capture;Config config;HWND automatic{},steam{},users{},groups{},highDisplay{},mdbAutomatic{};HWND edits[5]{},record{},status{},list{},toggle{};};
std::wstring Choose(HWND owner,bool file){ComPtr<IFileOpenDialog> dialog;winrt::check_hresult(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)));DWORD options{};dialog->GetOptions(&options);dialog->SetOptions(options|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|(file?FOS_FILEMUSTEXIST:FOS_PICKFOLDERS));if(FAILED(dialog->Show(owner)))return {};ComPtr<IShellItem> item;dialog->GetResult(&item);PWSTR p{};winrt::check_hresult(item->GetDisplayName(SIGDN_FILESYSPATH,&p));std::wstring path(p);CoTaskMemFree(p);return path;}
INT_PTR CALLBACK Dialog(HWND h,UINT message,WPARAM wp,LPARAM lp){auto d=reinterpret_cast<DialogState*>(GetWindowLongPtrW(h,DWLP_USER));
    if(message==WM_INITDIALOG){ApplyUiFont(h);d=reinterpret_cast<DialogState*>(lp);SetWindowLongPtrW(h,DWLP_USER,lp);SetWindowTextW(h,L"記録設定");auto control=[&](const wchar_t* cls,const wchar_t* text,DWORD style,int x,int y,int w,int height,int id){auto c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,x,y,w,height,h,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);return c;};
        const wchar_t* labels[]{L"ログフォルダー",L"対象セッションのログ",L"写真フォルダー（再帰）",L"出力フォルダー"};std::wstring values[]{d->config.logFolder,d->config.selectedLog,d->config.photoFolder,d->config.outputFolder};
        for(int i=0;i<3;++i){control(L"STATIC",labels[i],0,10,10+34*i,158,24,0);d->edits[i]=control(L"EDIT",values[i].c_str(),WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL|(i==1?ES_READONLY:0),170,8+34*i,430,26,100+i);if(i!=1)control(L"BUTTON",L"選択…",WS_TABSTOP,610,8+34*i,76,26,110+i);}
        control(L"STATIC",L"F12／日時なし画像フォルダー",0,10,112,158,24,0);d->steam=control(L"EDIT",d->config.steamFolder.c_str(),WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL,170,110,430,26,105);control(L"BUTTON",L"選択…",WS_TABSTOP,610,110,76,26,115);
        control(L"STATIC",L"対象VRChat PID（0=単一起動）",0,10,145,270,24,0);d->edits[4]=control(L"EDIT",std::to_wstring(d->config.processId).c_str(),WS_BORDER|ES_NUMBER|WS_TABSTOP,290,142,120,26,104);
        control(L"STATIC",L"自動開始とOCRは［設定］→［記録・OCR］で設定",0,10,176,675,28,0);
        d->users=control(L"BUTTON",L"ユーザーIDも保存する",BS_AUTOCHECKBOX|WS_TABSTOP,10,206,330,28,107);SendMessageW(d->users,BM_SETCHECK,d->config.saveUserIds?BST_CHECKED:BST_UNCHECKED,0);
        d->groups=control(L"BUTTON",L"グループIDも保存する",BS_AUTOCHECKBOX|WS_TABSTOP,350,206,330,28,108);SendMessageW(d->groups,BM_SETCHECK,d->config.saveGroupIds?BST_CHECKED:BST_UNCHECKED,0);
        d->highDisplay=control(L"BUTTON",L"高精度モード表示:ON/OFF",BS_AUTOCHECKBOX|WS_TABSTOP,10,236,330,28,109);SendMessageW(d->highDisplay,BM_SETCHECK,person_ocr::GetSettings().showHighPrecision?BST_CHECKED:BST_UNCHECKED,0);
        d->mdbAutomatic=control(L"BUTTON",d->config.mdbAutomatic&&app.mdbEnabled?L"MDB自動記録：ON":L"MDB自動記録：OFF",WS_TABSTOP,350,236,330,28,126);
        EnableWindow(d->mdbAutomatic,app.mdbEnabled&&!Recording());
        control(L"BUTTON",L"適用して閉じる",WS_TABSTOP,430,270,142,28,124);control(L"BUTTON",L"閉じる",WS_TABSTOP,580,270,105,28,IDCANCEL);
        control(L"EDIT",(L"設定保存先："+app.settings.wstring()).c_str(),WS_BORDER|ES_READONLY|ES_AUTOHSCROLL|WS_TABSTOP,10,270,410,28,125);
        d->status=control(L"STATIC",L"停止",0,10,307,675,42,0);d->list=control(L"EDIT",L"",WS_BORDER|WS_VSCROLL|ES_MULTILINE|ES_READONLY,10,357,675,225,0);SetTimer(h,1,500,nullptr);ScaleUiDialog(h);if(d->fixture)SetTimer(h,2,100,nullptr);return TRUE;
    }
    if(!d)return FALSE;
    if(message==WM_TIMER&&wp==2){KillTimer(h,2);d->fixtureOk=SendMessageW(d->highDisplay,BM_GETCHECK,0,0)==BST_UNCHECKED&&SendMessageW(d->users,BM_GETCHECK,0,0)==BST_UNCHECKED&&SendMessageW(d->groups,BM_GETCHECK,0,0)==BST_CHECKED&&!GetDlgItem(h,121)&&!GetDlgItem(h,122)&&IsWindowVisible(GetDlgItem(h,124))&&IsWindowVisible(GetDlgItem(h,IDCANCEL));RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);RECT pathBox{},saveBox{},closeBox{},overlap{};GetWindowRect(GetDlgItem(h,125),&pathBox);GetWindowRect(GetDlgItem(h,124),&saveBox);GetWindowRect(GetDlgItem(h,IDCANCEL),&closeBox);d->fixtureOk=d->fixtureOk&&!IntersectRect(&overlap,&pathBox,&saveBox)&&!IntersectRect(&overlap,&pathBox,&closeBox);d->capture(h);SendMessageW(d->users,BM_SETCHECK,BST_CHECKED,0);SendMessageW(d->groups,BM_SETCHECK,BST_UNCHECKED,0);SendMessageW(d->highDisplay,BM_SETCHECK,BST_CHECKED,0);SendMessageW(h,WM_COMMAND,124,0);auto saved=LoadConfig();bool legacy=false;auto ocr=JsonObject::Parse(winrt::to_hstring(ReadSettingsSection(testDataRoot,L"ocr",L"",legacy)));d->fixtureOk=d->fixtureOk&&saved.saveUserIds&&!saved.saveGroupIds&&ocr.GetNamedBoolean(L"showHighPrecision");EndDialog(h,IDOK);return TRUE;}
    if(message==WM_TIMER){bool active;std::wstring statusText;std::vector<Item> snapshot;{std::lock_guard<std::mutex> lock(mutex);active=running;statusText=state;snapshot=items;}SetWindowTextW(d->status,statusText.c_str());for(auto c:d->edits)if(c)EnableWindow(c,!active);for(int id:{110,112,115,122,124})EnableWindow(GetDlgItem(h,id),!active);EnableWindow(d->steam,!active);EnableWindow(d->automatic,!active);EnableWindow(d->users,!active);EnableWindow(d->groups,!active);EnableWindow(d->highDisplay,!active);EnableWindow(d->mdbAutomatic,!active&&app.mdbEnabled);try{auto latest=LatestLog(d->config.logFolder);SetWindowTextW(d->edits[1],latest.empty()?L"ログ未検出":latest.c_str());}catch(...){SetWindowTextW(d->edits[1],L"最新ログを一意に選択できません");}std::wstring rows;for(auto& i:snapshot)rows+=i.state+L" | "+i.path+L"\r\n"+i.reason+(i.output.empty()?L"":L"\r\n出力："+i.output)+L"\r\n\r\n";SetWindowTextW(d->list,rows.c_str());return TRUE;}
    if(message==WM_COMMAND){auto id=LOWORD(wp);try{
        if(id==115&&!Recording()){auto path=Choose(h,false);if(!path.empty())SetWindowTextW(d->steam,path.c_str());return TRUE;}
        if((id==110||id==112)&&!Recording()){auto path=Choose(h,id==111);if(!path.empty()){SetWindowTextW(d->edits[id-110],path.c_str());if(id==111)SetWindowTextW(d->edits[0],fs::path(path).parent_path().c_str());}return TRUE;}
        if(id==126&&app.mdbEnabled&&!Recording()){d->config.mdbAutomatic=!d->config.mdbAutomatic;SetWindowTextW(d->mdbAutomatic,d->config.mdbAutomatic?L"MDB自動記録：ON":L"MDB自動記録：OFF");return TRUE;}
        if(id==124){bool active;{std::lock_guard<std::mutex> lock(mutex);active=running;}if(active)return TRUE;
            d->config.saveUserIds=SendMessageW(d->users,BM_GETCHECK,0,0)==BST_CHECKED;d->config.saveGroupIds=SendMessageW(d->groups,BM_GETCHECK,0,0)==BST_CHECKED;d->config.steamFolder=Text(d->steam);
            d->config.processId=std::stoul(Text(d->edits[4]));d->config.logFolder=Text(d->edits[0]);d->config.photoFolder=Text(d->edits[2]);d->config.autoRecord=true;SetHighPrecisionVisible(SendMessageW(d->highDisplay,BM_GETCHECK,0,0)==BST_CHECKED,SerializeConfig(d->config),Data(L"stage3-settings.json").parent_path());app.mdb.ConfigureAutomatic(d->config.mdbAutomatic,app.performanceMode);if(app.mdbEnabled)app.mdb.QueueCached(app.allFiles);EndDialog(h,IDOK);
            return TRUE;}
        if(id==IDCANCEL){EndDialog(h,IDCANCEL);return TRUE;}
    }catch(const std::exception& e){MessageBoxW(h,winrt::to_hstring(e.what()).c_str(),L"Stage3 設定・監視エラー",MB_OK|MB_ICONERROR);}catch(...){MessageBoxW(h,L"設定・記録を保全しました。パスと権限を確認してください。",L"Stage3 エラー",MB_OK|MB_ICONERROR);}return TRUE;}
    if(message==WM_CLOSE){EndDialog(h,IDCANCEL);return TRUE;}return FALSE;
}
}
namespace {
ULONGLONG autoCreated=0,suppressedCreated=0;DWORD suppressedProcess=0;
std::function<ULONGLONG(DWORD)> creationFixture;
ULONGLONG Creation(DWORD pid){if(creationFixture)return creationFixture(pid);HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);FILETIME c{},e{},k{},u{};bool valid=h&&GetProcessTimes(h,&c,&e,&k,&u);if(h)CloseHandle(h);ULARGE_INTEGER n{};n.LowPart=c.dwLowDateTime;n.HighPart=c.dwHighDateTime;return valid?n.QuadPart:0;}
bool Alive(const std::vector<DWORD>& ids,DWORD pid,ULONGLONG created){return created&&std::find(ids.begin(),ids.end(),pid)!=ids.end()&&Creation(pid)==created;}
}
void ResidentTick(){
    try{auto processes=Processes();
        if(manualStopped&&!suppressedProcess&&processes.size()==1)manualStopped=false;
        if(suppressedProcess&&!Alive(processes,suppressedProcess,suppressedCreated)){suppressedProcess=0;suppressedCreated=0;manualStopped=false;}
        if(!app.residentMode){autoManaged=false;autoProcess=0;autoCreated=0;std::lock_guard<std::mutex> lock(mutex);if(!running&&state.find(L"失敗")==state.npos)state=L"停止（常駐モードOFF）";return;}
        if(autoManaged&&autoProcess&&!Alive(processes,autoProcess,autoCreated)){RequestStop();autoManaged=false;autoProcess=0;autoCreated=0;}
        if(autoManaged&&!Recording()){suppressedProcess=autoProcess;suppressedCreated=autoCreated;manualStopped=true;autoManaged=false;return;}
        if(Recording()){
            if(!autoManaged&&!Stopping()&&processes.size()==1){auto config=LoadConfig();if(!config.processId||config.processId==processes[0]){autoProcess=processes[0];autoCreated=Creation(autoProcess);autoManaged=autoCreated!=0;}}
            return;
        }
        {std::lock_guard<std::mutex> lock(mutex);if(journalBlocked)return;}
        if(manualStopped||processes.size()!=1)return;
        {std::lock_guard<std::mutex> lock(mutex);state=L"自動開始待機：VRChatと対応ログを確認中";}
        auto config=LoadConfig();if(!fs::is_directory(config.photoFolder))return;DWORD process=processes[0];if(config.processId&&config.processId!=process)return;
        auto created=Creation(process);auto log=LatestLog(config.logFolder);if(!created||log.empty())return;WIN32_FILE_ATTRIBUTE_DATA info{};ULARGE_INTEGER stamp{};
        if(!GetFileAttributesExW(log.c_str(),GetFileExInfoStandard,&info))return;stamp.LowPart=info.ftCreationTime.dwLowDateTime;stamp.HighPart=info.ftCreationTime.dwHighDateTime;if(stamp.QuadPart<created)return;
        Start(config);autoManaged=true;autoProcess=process;autoCreated=created;
    }catch(...){manualStopped=true;auto processes=Processes();if(processes.size()==1){suppressedProcess=processes[0];suppressedCreated=Creation(suppressedProcess);}std::lock_guard<std::mutex> lock(mutex);state=L"自動開始保留：記録設定・ログ・アクセス権を確認";}
}
void AutoTick(){if(app.closing||monitorDialogOpen||!NormalApplicationLaunch()||!testDataRoot.empty()||GetTickCount64()-autoChecked<2000)return;autoChecked=GetTickCount64();ResidentTick();}
bool Recording(){std::lock_guard<std::mutex> lock(mutex);return running;}
bool MdbAutomaticEnabled(){
    try{bool legacy=false;auto bytes=ReadSettingsSection(AppDirectory(),L"recording",L"",legacy);
        return bytes.empty()||JsonObject::Parse(winrt::to_hstring(bytes)).GetNamedBoolean(L"mdbAutomatic",true);
    }catch(...){return false;}
}
bool RecordingWithVrchat(){std::lock_guard<std::mutex> lock(mutex);return running&&!stop&&recordingVrchatPresent;}
bool RecordingOcr(){std::lock_guard<std::mutex> lock(mutex);return running&&recordingOcr;}
bool Stopping(){std::lock_guard<std::mutex> lock(mutex);return running&&stop;}
void RequestStop(){{std::lock_guard<std::mutex> lock(mutex);stop=true;if(running)state=L"停止処理中：進行中の保存を完了しています";}wake.notify_all();}
void ToggleRecording(){try{if(Recording()){if(Stopping())return;manualStopped=true;auto processes=Processes();if(processes.size()==1){suppressedProcess=processes[0];suppressedCreated=Creation(suppressedProcess);}autoManaged=false;RequestStop();return;}manualStopped=false;suppressedProcess=0;suppressedCreated=0;autoManaged=false;auto config=LoadConfig();Start(config);}catch(const std::exception& e){MessageBoxW(app.window,winrt::to_hstring(e.what()).c_str(),L"記録設定を確認してください",MB_OK|MB_ICONERROR);}catch(...){MessageBoxW(app.window,L"記録設定を確認してください。設定と記録は保全しています。",L"人物記録",MB_OK|MB_ICONERROR);}}
std::wstring MonitorStatus(){std::lock_guard<std::mutex> lock(mutex);return running||state.find(L"失敗")!=std::wstring::npos||state.find(L"自動開始")!=std::wstring::npos?state:L"";}
void Shutdown(){ {std::lock_guard<std::mutex> lock(mutex);stop=true;}wake.notify_all();if(app.window&&GetWindowThreadProcessId(app.window,nullptr)==GetCurrentThreadId()){while(Recording()){MsgWaitForMultipleObjectsEx(0,nullptr,20,QS_ALLINPUT,MWMO_INPUTAVAILABLE);MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE))if(m.message!=WM_QUIT){TranslateMessage(&m);DispatchMessageW(&m);}}}if(thread.joinable())thread.join();std::lock_guard<std::mutex> lock(mutex);running=false;if(state.find(L"失敗")==std::wstring::npos)state=L"停止";}
#include "PhotoJournalTests.inl"
void RunMonitorTests(const fs::path& directory,std::ostream& report){
    auto require=[&](bool ok,const char* label){if(!ok)throw std::runtime_error(label);report<<"PASS: "<<label<<'\n';};
    Shutdown();auto folder=directory/L"monitor";auto input=folder/L"input",output=folder/L"output";fs::create_directories(input);fs::create_directories(output);testDataRoot=folder;
    struct Cleanup{~Cleanup(){Shutdown();testDataRoot.clear();}}cleanup;
    {
        JournalState previous;std::map<std::wstring,Pending> pending;Pending p;p.item.path=L"journal-test.png";p.item.state=L"待機";pending.emplace(p.item.path,p);
        Journal(pending,&previous);auto path=Data(L"stage3-journal.json");
        struct Guard{HANDLE h=INVALID_HANDLE_VALUE;~Guard(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}} held;
        held.h=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);require(held.h!=INVALID_HANDLE_VALUE,"v0.4.19 journal identity handle");
        auto identity=[](HANDLE h){BY_HANDLE_FILE_INFORMATION info{};if(!GetFileInformationByHandle(h,&info))winrt::throw_last_error();return std::make_pair(info.nFileIndexHigh,info.nFileIndexLow);};
        auto original=identity(held.h);Journal(pending,&previous);
        auto currentIdentity=[&]{HANDLE h=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);if(h==INVALID_HANDLE_VALUE)winrt::throw_last_error();auto id=identity(h);CloseHandle(h);return id;};
        require(currentIdentity()==original,"v0.4.19 unchanged journal does not replace file");
        auto priorRevision=ThumbnailCache::Key(path.wstring());CloseHandle(held.h);held.h=INVALID_HANDLE_VALUE;Sleep(20);
        Journal(pending,&previous,true);require(ThumbnailCache::Key(path.wstring())!=priorRevision,"v0.4.19 forced intent journal writes even unchanged content");
        pending.begin()->second.item.reason=L"changed";Journal(pending,&previous);require(Restore().begin()->second.item.reason==L"changed","v0.4.19 changed journal persists");
        fs::remove(path);Journal(pending,&previous);require(fs::exists(path)&&Restore().size()==1,"v0.4.19 deleted journal is recreated");
        {std::ofstream external(path,std::ios::binary|std::ios::trunc);external<<"external change";}Journal(pending,&previous);require(Restore().begin()->second.item.reason==L"changed","v0.4.19 external journal change is repaired");
        fs::remove(path);
    }
    auto logPath=folder/L"output_log_2026-10-10_12-00-00.txt";auto switchedLog=folder/L"output_log_2026_10_10-12-01-00.txt";fs::remove(switchedLog);{std::ofstream file(logPath,std::ios::trunc);}
    Config config;config.logFolder=folder.wstring();config.photoFolder=input.wstring();config.outputFolder=output.wstring();config.selectedLog.clear();config.autoRecord=true;config.graceSeconds=1;config.retrySeconds=15;config.ocrEnabled=true;
    {JsonObject legacy;legacy.Insert(L"version",JsonValue::CreateNumberValue(1));AtomicJson(Data(L"stage3-settings.json"),legacy);auto old=LoadConfig();require(!old.autoStart&&old.steamFolder.empty()&&!old.saveUserIds&&old.saveGroupIds,"v0.4.13 legacy person settings do not enable resident recording");auto save=config;save.autoStart=false;save.steamFolder=input.wstring();save.saveUserIds=true;save.saveGroupIds=false;SaveConfig(save);auto restored=LoadConfig();require(!restored.autoStart&&restored.steamFolder==input.wstring()&&restored.saveUserIds&&!restored.saveGroupIds,"v0.4.5 auto-start and F12 folder settings roundtrip");}
    auto priorBackups=ReadBackupLedger(Data(L"backups.json"));
    auto ignored=input/L"existing.png";fs::copy_file(directory.parent_path()/L"xmp-日本語.png",ignored,fs::copy_options::overwrite_existing);
    auto switchedPhoto=input/L"sub"/L"new-session.png",burstPhoto=input/L"sub"/L"burst-session.png";fs::remove(switchedPhoto);fs::remove(burstPhoto);
    auto fresh=input/L"sub"/L"fresh.png",destination=fresh;fs::create_directories(fresh.parent_path());fs::remove(fresh);fs::remove(folder/L"stage3-journal.json");
    {std::lock_guard<std::mutex> lock(mutex);stop=false;running=true;journalBlocked=false;recordingVrchatPresent=false;state=L"初期化";}thread=std::thread(Monitor,config,true);
    auto wait=[&](auto complete){auto deadline=GetTickCount64()+20000;while(!complete()){if(GetTickCount64()>deadline)throw std::runtime_error("Stage3 monitor timeout");std::this_thread::sleep_for(std::chrono::milliseconds(20));}};
    wait([]{std::lock_guard<std::mutex> lock(mutex);return state.find(L"ログ・写真監視中")!=std::wstring::npos;});
    auto lineTime=[](Time t){ULARGE_INTEGER u{};u.QuadPart=t*10000;FILETIME f{u.LowPart,u.HighPart};SYSTEMTIME utc{},s{};FileTimeToSystemTime(&f,&utc);SystemTimeToTzSpecificLocalTime(nullptr,&utc,&s);wchar_t text[32]{};swprintf_s(text,L"%04u.%02u.%02u %02u:%02u:%02u",s.wYear,s.wMonth,s.wDay,s.wHour,s.wMinute,s.wSecond);return std::wstring(text);};
    auto now=Now();{std::ofstream file(logPath,std::ios::app);file<<winrt::to_string(lineTime(now-10000)+L" Log - [Behaviour] Joining wrld_aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa:1\n"+lineTime(now-9000)+L" Log - [Behaviour] OnPlayerJoined A (usr_11111111-1111-1111-1111-111111111111)\n"+lineTime(now)+L" Log - [VRC Camera] Took screenshot to: "+fresh.wstring()+L"\n");}
    fs::copy_file(directory.parent_path()/L"sample.jpg",fresh,fs::copy_options::overwrite_existing);
    // Use a genuine PNG with no capture date, to exercise photo-log fallback.
    fs::copy_file(directory.parent_path()/L"writer-alpha.png",fresh,fs::copy_options::overwrite_existing);
    auto originalFingerprint=MetadataFingerprint(fresh.wstring());
    wait([&]{std::lock_guard<std::mutex> lock(mutex);return std::any_of(items.begin(),items.end(),[&](auto& item){return item.path==fresh.wstring()&&item.state==L"待機";});});
    {std::ofstream file(switchedLog);file<<winrt::to_string(lineTime(now-10000)+L" Log - [Behaviour] Joining wrld_aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa:2\n"+lineTime(now-9000)+L" Log - [Behaviour] OnPlayerJoined B (usr_22222222-2222-2222-2222-222222222222)\n"+lineTime(now)+L" Log - [VRC Camera] Took screenshot to: "+switchedPhoto.wstring()+L"\n");}
    {std::ofstream file(switchedLog,std::ios::app);file<<winrt::to_string(lineTime(now+1000)+L" Log - [VRC Camera] Took screenshot to: "+burstPhoto.wstring()+L"\n");}
    fs::copy_file(directory.parent_path()/L"writer-alpha.png",switchedPhoto,fs::copy_options::overwrite_existing);fs::copy_file(directory.parent_path()/L"writer-alpha.png",burstPhoto,fs::copy_options::overwrite_existing);
    wait([&]{std::lock_guard<std::mutex> lock(mutex);return std::any_of(items.begin(),items.end(),[&](auto& item){return item.path==fresh.wstring()&&item.state==L"完了";});});
    wait([&]{std::lock_guard<std::mutex> lock(mutex);return std::any_of(items.begin(),items.end(),[&](auto& item){return item.path==switchedPhoto.wstring()&&item.state==L"完了";});});
    wait([&]{std::lock_guard<std::mutex> lock(mutex);return std::any_of(items.begin(),items.end(),[&](auto& item){return item.path==burstPhoto.wstring()&&item.state==L"完了";});});
    require(ReadPhotoSummary(switchedPhoto.wstring()).values[10]==L"未観測"&&ReadPhotoSummary(burstPhoto.wstring()).values[9]==L"B"&&ReadPhotoSummary(burstPhoto.wstring()).values[10]==L"連写のため候補記録なし","v0.4.2 watcher first photo eligible and follow-up members only");
    Shutdown();require(ReadPhotoSummary(fresh.wstring()).values[9]==L"A"&&ReadPhotoSummary(switchedPhoto.wstring()).values[9]==L"B","v0.4.1 log switch preserves pending old session and records new session separately");
    require(fs::exists(destination)&&ReadPhotoSummary(ignored.wstring()).xmpDetail.find(L"InstanceMembers")==std::wstring::npos,"Stage3 monitor overwrites recursive addition and excludes initial baseline");
    auto backups=ReadBackupLedger(Data(L"backups.json"));require(std::any_of(backups.begin(),backups.end(),[&](const auto& backup){return backup.source==fs::absolute(fresh).wstring()&&backup.sourceFingerprint==originalFingerprint&&MetadataFingerprint(backup.path)==backup.fingerprint&&InspectEditable(backup.path).values[5].find(L"【AutoBackup】")!=std::wstring::npos;}),"Stage3 mandatory AB backup preserves original data with marker");
    require(std::count_if(backups.begin(),backups.end(),[&](auto& backup){return backup.source==fs::absolute(burstPhoto).wstring()&&std::none_of(priorBackups.begin(),priorBackups.end(),[&](auto& prior){return prior.path==backup.path;});})==1,"v0.4.2 burst photo creates one mandatory backup");
    require(Photos(input.wstring()).size()==4,"Stage3 excludes AB backups from photo detection");
    auto restored=Restore();require(restored.size()==3&&std::all_of(restored.begin(),restored.end(),[](const auto& pair){return pair.second.item.state==L"完了";}),"Stage3 journal restores completed file without duplicate processing");
    require(ReadPhotoSummary(destination.wstring()).xmpDetail.find(L"InstanceMembers")!=std::wstring::npos,"Stage3 monitor output contains structured participant record");
    {
        auto f12Folder=folder/L"f12";fs::create_directories(f12Folder);auto f12Log=folder/L"steam-output-log.txt";auto time=Now()/1000*1000;{std::ofstream file(f12Log);file<<winrt::to_string(lineTime(time-10000)+L" Log - [Behaviour] Joining or Creating Room: F12 test world\n"+lineTime(time-10000)+L" Log - [Behaviour] Joining wrld_aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa:3~group(grp_aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa)~groupAccessType(public)\n"+lineTime(time-9000)+L" Log - [Behaviour] OnPlayerJoined F12Member (usr_33333333-3333-3333-3333-333333333333)\n");}
        config.ocrEnabled=false;config.photoFolder=config.steamFolder=f12Folder.wstring();config.selectedLog=f12Log.wstring();fs::remove(Data(L"stage3-journal.json"));{std::lock_guard<std::mutex> lock(mutex);stop=false;running=true;journalBlocked=false;recordingVrchatPresent=false;state=L"初期化";}thread=std::thread(Monitor,config,true);wait([]{std::lock_guard<std::mutex> lock(mutex);return state.find(L"ログ・写真監視中")!=state.npos;});
        time=Now()/1000*1000;auto stampText=lineTime(time);std::replace(stampText.begin(),stampText.end(),L'.',L'-');std::replace(stampText.begin(),stampText.end(),L' ',L'_');std::replace(stampText.begin(),stampText.end(),L':',L'-');auto photo=f12Folder/(L"VRChat_"+stampText+L".000_640x240.png");fs::copy_file(directory.parent_path()/L"writer-alpha.png",photo,fs::copy_options::overwrite_existing);ULARGE_INTEGER stamp{};stamp.QuadPart=time*10000;FILETIME fileTime{stamp.LowPart,stamp.HighPart};auto h=CreateFileW(photo.c_str(),FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);require(h!=INVALID_HANDLE_VALUE&&SetFileTime(h,nullptr,nullptr,&fileTime),"F12 monitor fixture timestamp");CloseHandle(h);auto original=MetadataFingerprint(photo.wstring());
        wait([&]{std::lock_guard<std::mutex> lock(mutex);return std::any_of(items.begin(),items.end(),[&](auto&i){return i.path==photo.wstring()&&i.state==L"完了";});});ToggleRecording();wait([]{return !Recording();});require(manualStopped&&!autoManaged&&!Recording(),"v0.4.5 manual stop suppresses automatic restart");manualStopped=false;auto summary=ReadPhotoSummary(photo.wstring());require(summary.xmpDetail.find(L"OCR無効")!=summary.xmpDetail.npos&&summary.values[10]==L"未観測","v0.4.13 OCR OFF saves F12 log information without recognition wait");require(summary.values[9]==L"F12Member"&&summary.xmpDetail.find(L"screenshot-filename")!=summary.xmpDetail.npos,"v0.4.5 F12 same-folder no-camera-log monitor saves inferred participants");require(summary.values[5]==L"F12 test world"&&summary.values[6]==L"wrld_aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa"&&GroupIds(summary.values[8]).size()==1&&summary.xmpDetail.find(L"UserId")==summary.xmpDetail.npos,"v0.4.8 monitor fills world/group and omits IDs by default");auto ledger=ReadBackupLedger(Data(L"backups.json"));require(std::any_of(ledger.begin(),ledger.end(),[&](auto& b){return b.source==fs::absolute(photo).wstring()&&b.sourceFingerprint==original&&MetadataFingerprint(b.path)==b.fingerprint&&InspectEditable(b.path).values[5].find(L"【AutoBackup】")!=std::wstring::npos;}),"v0.4.5 F12 monitor mandatory backup matches original");
    }
    {
        Shutdown();auto priorMode=app.residentMode,priorOcr=app.residentOcr;auto priorFixture=processFixture;auto priorCreation=creationFixture;
        struct CleanupResident{bool mode,ocr;std::function<std::vector<DWORD>()> processes;std::function<ULONGLONG(DWORD)> creation;~CleanupResident(){Shutdown();app.residentMode=mode;app.residentOcr=ocr;processFixture=processes;creationFixture=creation;manualStopped=false;autoManaged=false;autoProcess=0;autoCreated=0;suppressedProcess=0;suppressedCreated=0;}} guard{priorMode,priorOcr,priorFixture,priorCreation};
        auto isolated=folder/L"resident";fs::create_directories(isolated/L"photos");Config c;c.logFolder=isolated.wstring();c.photoFolder=(isolated/L"photos").wstring();SaveConfig(c);std::ofstream(isolated/L"output_log_2026_10_11-00-00-00.txt");fs::remove(Data(L"stage3-journal.json"));
        auto fixture=std::make_shared<std::pair<std::mutex,std::vector<DWORD>>>();auto setIds=[fixture](std::vector<DWORD> value){std::lock_guard<std::mutex> lock(fixture->first);fixture->second=std::move(value);};ULONGLONG lifetime=1;processFixture=[fixture]{std::lock_guard<std::mutex> lock(fixture->first);return fixture->second;};creationFixture=[&](DWORD){return lifetime;};app.residentMode=false;app.residentOcr=false;manualStopped=false;
        setIds({123});ResidentTick();require(!Recording(),"v0.4.13 resident OFF does not start for detected VRChat");app.residentMode=true;setIds({123,456});ResidentTick();require(!Recording(),"v0.4.13 multiple processes hold automatic start");
        setIds({123});ResidentTick();require(Recording()&&!RecordingOcr(),"v0.4.13 single process starts recording with OCR OFF");
        app.residentOcr=true;require(!RecordingOcr(),"v0.4.13 OCR option applies on next start only");app.residentOcr=false;
        ToggleRecording();wait([]{return !Recording();});ResidentTick();require(!Recording(),"v0.4.13 manual stop suppresses same process lifetime");
        ++lifetime;ResidentTick();require(Recording(),"v0.4.13 reused PID with new creation time starts new recording");
        setIds({});ResidentTick();wait([]{return !Recording();});require(!Recording(),"v0.4.13 process exit requests asynchronous safe stop");
        setIds({123});++lifetime;ResidentTick();require(Recording(),"v0.4.13 later VRChat launch restarts recording");app.residentMode=false;ResidentTick();require(Recording(),"v0.4.13 disabling resident mode preserves manual recording");Shutdown();
    }

}
void RunMonitorUiTests(const fs::path& folder,std::ostream& report,const std::function<void(HWND)>& capture){auto previous=testDataRoot;auto priorOpen=monitorDialogOpen;struct Restore{fs::path path;bool open;~Restore(){testDataRoot=path;monitorDialogOpen=open;}}restore{previous,priorOpen};testDataRoot=folder/L"v048-ui-settings";fs::create_directories(testDataRoot);monitorDialogOpen=true;DialogState d;d.fixture=true;d.capture=capture;d.config.logFolder=d.config.photoFolder=folder.wstring();auto priorHigh=person_ocr::GetSettings().showHighPrecision;struct Template{DLGTEMPLATE dialog;WORD menu,cls,title;}t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER,0,0,0,0,350,270},0,0,0};DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.dialog,app.window,Dialog,reinterpret_cast<LPARAM>(&d));SetHighPrecisionVisible(priorHigh);if(!d.fixtureOk)throw std::runtime_error("v0.4.8 ID settings UI defaults/save");report<<"PASS: v0.4.8 person settings checkbox defaults and save roundtrip\n";}
void ShowMonitorDialog(){struct Pause{Pause(){monitorDialogOpen=true;}~Pause(){monitorDialogOpen=false;}}pause;try{DialogState d;d.config=LoadConfig();struct Template{DLGTEMPLATE dialog;WORD menu,cls,title;}t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER,0,0,0,0,350,270},0,0,0};DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.dialog,app.window,Dialog,reinterpret_cast<LPARAM>(&d));}catch(...){MessageBoxW(app.window,L"Stage3設定が読めません。元ファイルを保全し、監視は開始しません。",L"Stage3",MB_OK|MB_ICONERROR);}}
std::vector<std::pair<DWORD,uint64_t>> ObservationProcesses(){std::vector<std::pair<DWORD,uint64_t>> out;for(auto pid:Processes())out.push_back({pid,Creation(pid)});return out;}
std::wstring ObservationLogFolder(){return LoadConfig().logFolder;}
}
