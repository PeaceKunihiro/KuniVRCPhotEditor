#include "ViewerRuntime.h"
#include "CacheExchange.h"
#include "MyList.h"
#include "BackupManager.h"
#include "CacheSettingsDialog.inl"
void ConfigureDiskCache(){
    if(!app.diskCache)app.bookmarkCache=false;
    ++app.diskGeneration;app.diskPrefetchCursor=app.diskPrefetchCount=0;
    app.disk.Configure(RuntimeDataDirectory(AppDirectory(),L"ThumbnailDiskCache"),{app.diskCache,size_t(app.diskCacheMiB)*1024*1024,app.diskCacheMinutes,app.diskCacheVisits,app.bookmarkCache,app.bookmarks,AppDataFile(AppDirectory(),L"backups.json")});
    ConfigureBackupStorage(AppDataFile(AppDirectory(),L"backups.json"),&app.disk);
    {std::lock_guard<std::mutex> lock(app.mutex);app.jobs.erase(std::remove_if(app.jobs.begin(),app.jobs.end(),[](auto& j){return j.diskPrefetch;}),app.jobs.end());}
    if(!app.folder.empty()&&app.disk.PriorityFolder(app.folder))app.disk.Visit(app.folder);
    ScheduleBookmarkPrefetch();
}
bool SetBookmarkCache(bool enabled,bool notify){
    if(notify)MessageBoxW(app.window,enabled?L"ディスクキャッシュを有効にし、ブックマーク配下の画像サムネイルを優先して保存します。容量上限内で古いキャッシュが整理されます。":L"キャッシュ対象は利用頻度から自動判定します。保存済みキャッシュはこの切替では削除しません。以後の容量整理や明示削除の対象にはなります。",L"ブックマークキャッシュ",MB_OK|MB_ICONINFORMATION);
    app.bookmarkCache=enabled;if(enabled)app.diskCache=true;ConfigureDiskCache();SaveSettings();return true;
}
namespace {
void CompleteManualCache(bool cancelled,const wchar_t* reason=nullptr){
    auto count=app.manualCacheCursor;
    auto text=(cancelled?std::wstring(L"キャッシュ追加を中止しました。"):std::wstring(L"キャッシュ追加が完了しました。"))+
        L"\r\n処理: "+std::to_wstring(count)+L" / "+std::to_wstring(app.manualCacheFiles.size())+
        L"枚";
    if(app.memoryCache)text+=L"\r\nメモリ: "+std::to_wstring(app.manualMemoryCount)+L"枚";
    if(app.manualCacheDisk)text+=L"\r\nディスク: "+std::to_wstring(app.manualDiskCount)+L"枚（未保持 "+std::to_wstring(count-app.manualDiskCount)+L"枚）";
    if(app.manualCacheMdb)text+=L"\r\nMDB構築は別のバックグラウンド処理です。完了は別途通知します。";
    text+=L"\r\n各件数は既存の保持分を含みます。";
    bool skipped=(app.memoryCache&&app.manualMemoryCount<count)||(app.manualCacheDisk&&app.manualDiskCount<count);
    if(skipped)text+=L"\r\n容量上限・優先対象・対象外画像・読取り／保存失敗により、保持できない画像があります。既存項目の追い出しは行いません。";
    if(app.manualCacheErrors)text+=L"\r\n読取り／処理失敗: "+std::to_wstring(app.manualCacheErrors)+L"枚";
    if(reason)text+=L"\r\n"+std::wstring(reason);
    app.manualCacheActive=false;app.manualCacheWaiting=false;app.manualCacheFiles.clear();
    Counts(text);
    if(app.manualCacheNotify&&(!cancelled||reason)&&!app.closing)MessageBoxW(app.window,text.c_str(),L"キャッシュする",MB_OK|(skipped||reason?MB_ICONWARNING:MB_ICONINFORMATION));
}
}
void StartManualCache(bool notify){
    if(app.manualCacheActive||app.folder.empty()||app.folderPending||app.saving||app.backupBusy)return;
    if(app.mylistView||GuiShellManaging()){Counts(L"通常のフォルダー表示で実行してください。");return;}
    if(!app.memoryCache&&!app.diskCache&&!app.mdbEnabled){Counts(L"MDBは無効のため構築をスキップしました。キャッシュ設定で対象を有効にしてください。");if(notify)MessageBoxW(app.window,L"MDBは無効のため構築をスキップしました。キャッシュ設定で対象を有効にしてください。",L"キャッシュする",MB_OK);return;}
    auto files=app.allFiles;
    if(files.empty()){MessageBoxW(app.window,L"表示中のフォルダーに対象画像がありません。",L"キャッシュする",MB_OK|MB_ICONINFORMATION);return;}
    SortFiles(files,0);
    std::wstring text=L"表示中フォルダー直下の画像をファイル名順にキャッシュへ追加します。サブフォルダーは含みません。\r\n対象: ";
    if(app.memoryCache)text+=L"メモリ";
    if(app.diskCache)text+=L"・ディスクサムネイル";
    if(app.mdbEnabled)text+=L"・MDB（別途バックグラウンド構築）";else text+=L"\r\nMDBは無効のため構築をスキップします。";
    text+=L"\r\nOFFのキャッシュ設定は変更しません。既存の保持分を残し、設定容量の空きに収まる画像のみ追加します。";
    if(app.bookmarkCache)text+=L"\r\nブックマーク優先は維持し、既存のブックマーク対象キャッシュも削除しません。";
    if(app.diskCache&&app.disk.Indexing())text+=L"\r\nサムネイルの追加はディスクの集計後に始まります。";
    if(notify)MessageBoxW(app.window,text.c_str(),L"キャッシュする",MB_OK|MB_ICONINFORMATION);
    bool mdbStarted=app.mdbEnabled&&app.mdb.QueueBuild(app.folder,files,notify);
    if(app.mdbEnabled&&!mdbStarted&&notify)MessageBoxW(app.window,L"MDB構築を開始できませんでした。MDB設定を確認してください。",L"MDB構築",MB_OK);
    if(!app.memoryCache&&!app.diskCache){Counts(mdbStarted?L"MDBバックグラウンド構築を開始しました。":L"MDB構築を開始できませんでした。");return;}
    app.manualCacheFiles=std::move(files);app.manualCacheCursor=app.manualMemoryCount=app.manualDiskCount=app.manualMdbCount=app.manualCacheErrors=0;
    app.manualCacheNotify=notify;app.manualCacheThumbnailGeneration=app.thumbnailGeneration;
    app.manualCacheGeneration=app.generation;app.manualCacheDiskGeneration=app.diskGeneration;
    app.manualCacheDiskTicket=app.disk.Ticket();
    app.manualCacheDisk=app.diskCache;app.manualCacheMdb=mdbStarted;
    app.manualCacheActive=true;app.manualCacheWaiting=false;
    const auto* state=app.manualCacheDisk&&app.disk.Indexing()?
        L"ディスクキャッシュの集計待ち: ":L"キャッシュ追加を開始: ";
    Counts(state+std::to_wstring(app.manualCacheFiles.size())+L"枚");
    ScheduleBookmarkPrefetch();
}
void FinishManualCache(const Result& result){
    if(!app.manualCacheActive||result.job.generation!=app.manualCacheGeneration||result.job.diskGeneration!=app.manualCacheDiskGeneration||
        result.job.thumbnailGeneration!=app.manualCacheThumbnailGeneration)return;
    app.manualCacheWaiting=false;++app.manualCacheCursor;
    app.manualMemoryCount+=result.cacheMemory;app.manualDiskCount+=result.cacheDisk;app.manualMdbCount+=result.cacheMdb;
    if(!result.error.empty())++app.manualCacheErrors;
    Counts(L"キャッシュ追加中: "+std::to_wstring(app.manualCacheCursor)+L" / "+std::to_wstring(app.manualCacheFiles.size())+L"枚");
    ScheduleBookmarkPrefetch();
}
void ScheduleBookmarkPrefetch(){
    if(app.manualCacheActive){
        if(app.generation!=app.manualCacheGeneration||app.diskGeneration!=app.manualCacheDiskGeneration||app.thumbnailGeneration!=app.manualCacheThumbnailGeneration||
            (app.manualCacheDisk&&app.disk.Ticket()!=app.manualCacheDiskTicket)){CompleteManualCache(true);}
        else if(app.manualCacheCursor>=app.manualCacheFiles.size()){CompleteManualCache(false);return;}
        else {
            if(app.manualCacheWaiting||app.closing||app.stopping||app.saving||app.backupBusy)return;
            if(app.manualCacheDisk){
                using Inventory=DiskThumbnailCache::Inventory;
                auto state=app.disk.GetInventory(app.manualCacheDiskTicket);
                if(state==Inventory::Preparing)return;
                if(state!=Inventory::Ready){
                    CompleteManualCache(true,L"ディスクキャッシュの一覧を確認できませんでした。キャッシュ設定を確認してください。");
                    return;
                }
            }
            std::lock_guard<std::mutex> lock(app.mutex);
            if(app.thumbnailActive||std::any_of(app.jobs.begin(),app.jobs.end(),[](auto& j){return j.kind==JobKind::Thumbnail;}))return;
            Job job{JobKind::Thumbnail,app.generation,0,-1,app.manualCacheFiles[app.manualCacheCursor],L"",app.thumbnailGeneration,256};
            job.diskPrefetch=true;job.manualCache=true;job.diskGeneration=app.diskGeneration;
            job.manualDisk=app.manualCacheDisk;job.manualMdb=false;
            app.manualCacheWaiting=true;app.jobs.push_back(std::move(job));app.wake.notify_all();return;
        }
    }
    if(app.closing||app.stopping||app.folderPending||app.saving||app.backupBusy||app.sorting||app.folder.empty()||app.disk.Indexing())return;
    size_t limit=app.disk.PrefetchLimit(app.folder);if(!limit||app.diskPrefetchCount>=limit||app.diskPrefetchCursor>=app.allFiles.size())return;
    std::lock_guard<std::mutex> lock(app.mutex);
    if(app.thumbnailActive||std::any_of(app.jobs.begin(),app.jobs.end(),[](auto& j){return j.kind==JobKind::Thumbnail;}))return;
    Job job{JobKind::Thumbnail,app.generation,0,-1,app.allFiles[app.diskPrefetchCursor++],L"",app.thumbnailGeneration,256};job.diskPrefetch=true;job.diskGeneration=app.diskGeneration;
    ++app.diskPrefetchCount;app.jobs.push_back(std::move(job));app.wake.notify_all();
}
void ShowDiskCacheDialog(const std::function<void(HWND)>& inspect){ShowCacheSettings(1,inspect);}

void PollManualMdbBuild(){
    static std::vector<MdbBuildResult> ready;static std::wstring previous;
    for(auto& result:app.mdb.TakeBuildResults())ready.push_back(std::move(result));
    auto status=app.mdb.Status();std::wstring text;
    if(status.buildTotal)text=L"MDBバックグラウンド構築: "+std::to_wstring(status.buildDone)+L" / "+std::to_wstring(status.buildTotal)+(status.buildPaused?L"（表示処理を優先して待機中）":L"");
    if(text!=previous){previous=text;if(!text.empty())Counts(text);}
    if(app.sorting||app.searching||app.saving||app.backupBusy||app.folderPending||app.closing)return;
    auto results=std::move(ready);ready.clear();
    for(auto& r:results){auto message=(r.cancelled?std::wstring(L"MDBバックグラウンド構築を中止しました。"):std::wstring(L"MDBバックグラウンド構築が完了しました。"))+L"\r\n"+r.folder+L"\r\n処理: "+std::to_wstring(r.done)+L" / "+std::to_wstring(r.total)+L"枚\r\n保持済み: "+std::to_wstring(r.saved)+L"枚 / 未保持・対象外: "+std::to_wstring(r.skipped)+L"枚 / 失敗: "+std::to_wstring(r.failed)+L"枚\r\n確定済みデータは保持します。容量上限・保護対象・読取り状態により未保持の画像があります。";Counts(message);if(r.notify)MessageBoxW(app.window,message.c_str(),L"MDB構築",MB_OK|((r.failed||r.skipped)?MB_ICONWARNING:MB_ICONINFORMATION));}
}
