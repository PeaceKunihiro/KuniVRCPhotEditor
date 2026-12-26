#include "ViewerRuntime.h"
#include <unordered_map>
#include <unordered_set>
namespace {
bool Active(const Job& j){return !app.stopping&&j.generation==app.currentGeneration&&((j.kind!=6&&j.kind!=12&&j.kind!=13&&j.kind!=FolderRefreshJob)||j.searchGeneration==app.currentSearchGeneration)&&(j.kind!=10||j.selection==app.currentSelection)&&(j.kind!=14||MdbApplyCurrent(j))&&(j.kind!=FolderRefreshJob||j.folderRefreshRevision==app.folderRefreshRevision);}
void Deliver(Result result){
    auto deliverable=[&]{return !app.stopping&&(result.job.kind==FolderRefreshJob||Active(result.job));};
    if(!deliverable())return;
    std::unique_lock<std::mutex> lock(app.mutex);
    app.wake.wait(lock,[&]{return app.stopping||app.results.size()<32;});
    if(!deliverable())return;
    bool notify=app.results.empty();
    app.results.push_back(std::move(result));
    if(notify)PostMessageW(app.window,WM_RESULTS,0,0);
}

bool MatchesSearch(const Job& job,const std::wstring& file,IWICImagingFactory* factory){
    if(SearchContains(fs::path(file).filename().wstring(),job.query))return true;
    if(!job.metadataSearch)return false;
    if(job.useMdb)return SearchContains(app.mdb.Read(file,-1,true,false,[&]{return Active(job);}).text,job.query);

    auto revision=ThumbnailCache::Key(file);
    auto summary=ReadPhotoSummary(file);
    std::wstring metadata=summary.xmpDetail;
    for(size_t i=3;i<summary.values.size();++i){metadata+=L"\n";metadata+=summary.values[i];}
    if(factory&&!Same(fs::path(file).extension().wstring(),L".webp")){
        ComPtr<IWICBitmapDecoder> decoder;
        if(SUCCEEDED(factory->CreateDecoderFromFilename(file.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder))){
            ComPtr<IWICMetadataQueryReader> reader;
            if(SUCCEEDED(decoder->GetMetadataQueryReader(&reader))){
                int count=0;bool unsupported=false,failed=false;
                Metadata(reader.Get(),L"",metadata,0,count,unsupported,failed);
            }
        }
    }
    if(revision!=ThumbnailCache::Key(file))throw std::runtime_error("Search input changed");
    return SearchContains(metadata,job.query);
}

bool ReadyForFolderRefresh(const fs::path& path){
    // A writer holding the file open conflicts with this read-only share mode.
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{};
    bool ready=GetFileSizeEx(file,&size)&&size.QuadPart>0;
    CloseHandle(file);
    return ready;
}

void MergeRefreshedCategories(Job& job,Result& result,const std::vector<std::wstring>& previousMatches,
        std::vector<std::wstring> visibleAdded){
    auto active=[&]{return Active(job);};
    std::unordered_map<std::wstring,size_t> rank;
    for(size_t i=0;i<job.files.size();++i)rank.emplace(job.files[i],i);
    auto indexOf=[&](const std::wstring& path){
        auto found=rank.find(path);
        return found==rank.end()?job.files.size():found->second;
    };

    Job category{FolderRefreshJob,job.generation};
    category.searchGeneration=job.searchGeneration;
    category.folderRefreshRevision=job.folderRefreshRevision;
    category.categoryMode=job.categoryMode;
    category.files=std::move(visibleAdded);
    RunCategory(category,result);
    if(!active())return;

    if(job.categoryMode==2){
        auto records=std::move(job.existingPersonRecords);
        for(auto& record:result.personRecords)records.push_back(std::move(record));
        std::stable_sort(records.begin(),records.end(),[&](const auto& a,const auto& b){return indexOf(a.path)<indexOf(b.path);});
        BuildPersonView(records,app.idNames.Snapshot(),L"",result,active);
        result.personRecords=std::move(records);
        return;
    }

    if(previousMatches.size()!=job.existingCategoryRows.size()||result.files.size()!=result.mdbRows.size())
        throw std::runtime_error("Inconsistent folder category rows");
    std::vector<std::pair<std::wstring,MdbRow>> rows;
    std::unordered_map<std::wstring,std::wstring> labels;
    rows.reserve(previousMatches.size()+result.files.size());
    for(size_t i=0;i<previousMatches.size();++i){
        auto& row=job.existingCategoryRows[i];
        labels.try_emplace(row.key,row.label);
        rows.emplace_back(previousMatches[i],std::move(row));
    }
    for(size_t i=0;i<result.files.size();++i){
        auto& row=result.mdbRows[i];
        labels.insert_or_assign(row.key,row.label);
        rows.emplace_back(std::move(result.files[i]),std::move(row));
    }
    std::stable_sort(rows.begin(),rows.end(),[&](const auto& a,const auto& b){
        if(a.second.key==b.second.key)return indexOf(a.first)<indexOf(b.first);
        return CategoryGroupBefore(a.second.key,labels.at(a.second.key),b.second.key,labels.at(b.second.key));
    });
    result.files.clear();
    result.mdbRows.clear();
    for(auto& [path,row]:rows){
        row.label=labels.at(row.key);
        result.files.push_back(std::move(path));
        result.mdbRows.push_back(std::move(row));
    }
}

void ScanFolderRefresh(Job& job,Result& result,IWICImagingFactory* factory){
    auto active=[&]{return Active(job);};
    auto previousMatches=std::move(job.destinations);
    job.destinations.clear();
    std::unordered_set<std::wstring> known;
    for(const auto& path:job.files)known.insert(PathKeyForMdb(path));
    std::vector<std::wstring> added,visibleAdded;
    for(const auto& item:fs::directory_iterator(job.path)){
        if(!active())return;
        if(!BrowserImageExtension(item.path())||!known.insert(PathKeyForMdb(item.path().wstring())).second)continue;
        std::error_code error;
        if(!item.is_regular_file(error)||!ReadyForFolderRefresh(item.path()))continue;
        auto path=item.path().wstring();
        bool visible=job.showBackupImages||!SearchContains(item.path().filename().wstring(),L"AB_");
        try{if(visible&&!job.query.empty())visible=MatchesSearch(job,path,factory);}
        catch(const MdbReadCancelled&){throw;}
        catch(...){continue;} // Retry a temporarily unreadable search input on the next scan.
        added.push_back(path);
        if(visible)visibleAdded.push_back(std::move(path));
    }
    if(added.empty()||!active())return;
    job.files.insert(job.files.end(),added.begin(),added.end());
    SortFiles(job.files,job.sortMode,active);
    if(!active())return;
    if(!visibleAdded.empty()){
        if(job.categoryMode)MergeRefreshedCategories(job,result,previousMatches,std::move(visibleAdded));
        else if(job.query.empty()){
            for(const auto& path:job.files)if(job.showBackupImages||!SearchContains(fs::path(path).filename().wstring(),L"AB_"))result.files.push_back(path);
        }else{
            std::unordered_set<std::wstring> visible;
            for(const auto& path:previousMatches)visible.insert(PathKeyForMdb(path));
            for(const auto& path:visibleAdded)visible.insert(PathKeyForMdb(path));
            for(const auto& path:job.files)if(visible.count(PathKeyForMdb(path)))result.files.push_back(path);
        }
    }
    job.destinations=std::move(added);
}
}
bool SearchContains(const std::wstring& text,const std::wstring& query){if(query.empty())return true;return FindNLSStringEx(LOCALE_NAME_INVARIANT,FIND_FROMSTART|NORM_IGNORECASE,text.c_str(),static_cast<int>(text.size()),query.c_str(),static_cast<int>(query.size()),nullptr,nullptr,nullptr,0)>=0;}
void CancelSearch(){
    bool busy=app.sorting||app.searching;++app.searchGeneration;app.currentSearchGeneration=app.searchGeneration;
    app.sorting=app.searching=false;if(busy)app.categoryMode=app.mdbEnabled?app.displayCategoryMode:0;
    {std::lock_guard<std::mutex> lock(app.mutex);app.jobs.erase(std::remove_if(app.jobs.begin(),app.jobs.end(),[](auto& j){return j.kind==6||j.kind==12||j.kind==13;}),app.jobs.end());}
    SetWindowTextW(app.searchButton,L"検索");EnableWindow(app.list,TRUE);if(busy){SaveSettings(false);StopActivity();SetTimer(app.window,ThumbnailTimer,30,nullptr);}UpdateEditorControls();UpdateMdbDisplayPriority();app.wake.notify_all();
}
void StartSearch(const std::wstring& query,const std::wstring& preserve){FlushSelectionUpdate();if(app.folder.empty()||app.folderPending||app.saving||app.backupBusy)return;if(!GuardTransition([query,preserve]{StartSearch(query,preserve);}))return;auto category=app.categoryMode;CancelSearch();app.categoryMode=category;Job job{6,app.generation};job.query=query;job.metadataSearch=app.metadataSearch;job.useMdb=app.mdbEnabled;for(auto& file:app.allFiles)if(ShowImage(file))job.files.push_back(file);job.searchGeneration=app.searchGeneration;job.preserve=!preserve.empty()?preserve:app.selected>=0?app.files[app.selected]:L"";app.searchQuery=query;app.searching=true;app.mdb.SetDisplayBusy(true);UpdateEditorControls();SetWindowTextW(app.searchButton,L"中止");Queue(std::move(job));Counts(L"検索中…");}
void CommitDisplay(std::vector<std::wstring> files,const std::wstring& preserve,bool keepView,bool reuseThumbnails,int sortedMode){
    CaptureCategoryState();
    if(app.categoryMode&&app.mdbEnabled&&!app.categoryCommitting&&!files.empty()){
        // Preserve the existing transition/selection behavior without decoding the temporary flat list.
        {struct Guard{bool committing=app.categoryCommitting,deferred=app.deferThumbnails;Guard(){app.categoryCommitting=true;app.deferThumbnails=true;}~Guard(){app.categoryCommitting=committing;app.deferThumbnails=deferred;}} guard;
         app.mdbRows.clear();CommitDisplay(files,preserve,false,true);}
        app.restoreSelection=SelectedFiles();StartCategory(files,preserve,sortedMode);return;
    }
    if(!app.categoryCommitting)app.mdbRows.clear();app.mdbSelectionChanges.clear();
    files.erase(std::remove_if(files.begin(),files.end(),[](auto& path){return app.folderItems.count(path)||!ShowImage(path);}),files.end());
    if(!app.mylistView&&!app.folder.empty())files.insert(files.begin(),app.directories.begin(),app.directories.end());
    std::wstring anchor;
    int anchorY=0;
    std::unordered_multimap<std::wstring,std::pair<int,std::wstring>> retained;
    size_t slotCount=0;
    if(keepView){
        RECT client{};GetClientRect(app.list,&client);
        int closest=INT_MAX;
        for(int i=ListView_GetNextItem(app.list,-1,LVNI_VISIBLEONLY);i>=0&&i<int(app.files.size());i=ListView_GetNextItem(app.list,i,LVNI_VISIBLEONLY)){
            RECT bounds{},intersection{};
            if(!ListView_GetItemRect(app.list,i,&bounds,LVIR_BOUNDS)||!IntersectRect(&intersection,&client,&bounds)||bounds.top>=closest)continue;
            closest=bounds.top;anchor=app.files[i];anchorY=bounds.top;
        }
    }
    if(keepView||reuseThumbnails){
        slotCount=app.slotOwners.size();
        for(int slot=0;slot<int(slotCount);++slot){
            int owner=app.slotOwners[slot];
            if(owner<0||owner>=int(app.files.size())||!app.thumbnailDone[owner]||app.thumbnailFailed[owner]||app.thumbnailKeys[owner].empty())continue;
            try{if(app.thumbnailKeys[owner]==ThumbnailCache::Key(app.files[owner]))retained.emplace(app.files[owner],std::make_pair(slot,app.thumbnailKeys[owner]));}catch(...){} // Changed/missing sources must be requested again.
        }
    }
    ++app.thumbnailGeneration;app.currentThumbnailGeneration=app.thumbnailGeneration;
    app.updatingSelection=true;
    if(keepView)SendMessageW(app.list,WM_SETREDRAW,FALSE,0);
    ListView_EnableGroupView(app.list,FALSE);ListView_RemoveAllGroups(app.list);ListView_DeleteAllItems(app.list);Select(-1);app.files=std::move(files);app.loaded=0;ResetThumbnailTracking();
    if(keepView||reuseThumbnails)app.slotOwners.resize(slotCount,-1);
    auto placeholder=Thumbnail({},app.activeThumbnailWidth);ImageList_Replace(app.thumbs,0,placeholder,nullptr);DeleteObject(placeholder);
    int selected=-1;SendMessageW(app.list,WM_SETREDRAW,FALSE,0);
    int anchorIndex=-1;
    for(int i=0;i<static_cast<int>(app.files.size());++i){
        const auto& path=app.files[i];
        auto name=fs::path(path).filename().wstring();
        auto saved=retained.find(path);
        LVITEMW item{};item.mask=LVIF_TEXT|LVIF_IMAGE;item.iItem=i;item.iImage=saved==retained.end()?0:saved->second.first+1;item.pszText=name.data();
        if(ListView_InsertItem(app.list,&item)>=0&&saved!=retained.end()){
            int slot=saved->second.first;app.itemSlots[i]=slot;app.slotOwners[slot]=i;
            app.thumbnailKeys[i]=std::move(saved->second.second);app.thumbnailDone[i]=true;++app.loaded;
            retained.erase(saved);
        }
        if(Same(path,preserve))selected=i;
        if(anchorIndex<0&&!anchor.empty()&&path==anchor)anchorIndex=i;
    }
    SetupMdbGroups();SendMessageW(app.list,WM_SETREDRAW,TRUE,0);ArrangeImages();InvalidateRect(app.list,nullptr,TRUE);Counts(app.files.empty()?L"該当する画像がありません":L"サムネイル読込み中");if(selected>=0){ListView_SetItemState(app.list,selected,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);if(!keepView&&!app.categoryMode)ListView_EnsureVisible(app.list,selected,FALSE);}if(!app.restoreSelection.empty()){auto restore=std::move(app.restoreSelection);app.restoreSelection.clear();app.updatingSelection=true;int focus=-1;auto key=[](std::wstring path){if(!path.empty())CharLowerBuffW(path.data(),static_cast<DWORD>(path.size()));return path;};std::unordered_set<std::wstring> selectedPaths;for(auto& path:restore)selectedPaths.insert(key(path));for(int i=0;i<static_cast<int>(app.files.size());++i)if(selectedPaths.count(key(app.files[i]))){ListView_SetItemState(app.list,i,LVIS_SELECTED,LVIS_SELECTED);if(focus<0||Same(app.files[i],preserve))focus=i;}app.updatingSelection=false;if(focus>=0){ListView_SetItemState(app.list,focus,LVIS_FOCUSED,LVIS_FOCUSED);ListView_SetSelectionMark(app.list,focus);Select(focus,false);}}app.updatingSelection=false;app.mdbSelectionChanges.clear();app.selectionPending=false;app.selectionCountsDirty=true;
    if(anchorIndex>=0){
        ListView_EnsureVisible(app.list,anchorIndex,FALSE);
        RECT bounds{};
        if(ListView_GetItemRect(app.list,anchorIndex,&bounds,LVIR_BOUNDS))ListView_Scroll(app.list,0,bounds.top-anchorY);
    }
    int focus=ListView_GetNextItem(app.list,-1,LVNI_FOCUSED);if(focus>=0&&app.selected!=focus)Select(focus,false);ScheduleThumbnails();
}
void SearchWorker(){WorkerLifetime lifetime;auto initialized=RoInitialize(RO_INIT_MULTITHREADED);ComPtr<IWICImagingFactory> factory;CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory));
    while(!app.stopping){Job job;{std::unique_lock<std::mutex> lock(app.mutex);auto next=[&]{
        auto foreground=std::find_if(app.jobs.begin(),app.jobs.end(),[](const Job& j){return j.kind>=6&&j.kind!=FolderRefreshJob;});
        return foreground!=app.jobs.end()?foreground:std::find_if(app.jobs.begin(),app.jobs.end(),[](const Job& j){return j.kind==FolderRefreshJob;});
    };app.wake.wait(lock,[&]{return app.stopping||next()!=app.jobs.end();});if(app.stopping)break;auto it=next();job=std::move(*it);app.jobs.erase(it);}
        if(job.kind==FolderRefreshJob){
            Result refresh;
            try{if(Active(job))ScanFolderRefresh(job,refresh,factory.Get());}
            catch(...){refresh.error=L"フォルダーの自動更新を保留しました。";}
            refresh.job=std::move(job);
            Deliver(std::move(refresh));
            continue;
        }
        if(!Active(job))continue;Result result;result.job=job;
        try{if(job.kind==10||job.kind==11){RunBatchJob(job,result);}
        else if(job.kind==14){ReadMdbApply(job,result);}
        else if(job.kind==13){RunCategory(job,result);}
        else if(job.kind==12){result.files=job.files;SortFiles(result.files,job.sortMode,[&]{return Active(job);});}
        else if(job.kind==6){int examined=0;for(auto& file:job.files){if(!Active(job))break;bool hit=false;try{hit=MatchesSearch(job,file,factory.Get());}catch(...){++result.failures;}
                if(!Active(job))break;if(hit)result.files.push_back(file);if(++examined%25==0){Result progress;progress.job.kind=job.kind;progress.job.generation=job.generation;progress.job.selection=job.selection;progress.job.searchGeneration=job.searchGeneration;progress.progress=true;progress.text=L"検索中: "+std::to_wstring(examined)+L" / "+std::to_wstring(job.files.size());if(Active(job))QueueProgress(std::move(progress));}}
                SortFiles(result.files,job.sortMode,[&]{return Active(job);});
            }else if(job.kind==7)result.backups=FindBackups(job.path,job.destination);
            else if(job.kind==8){std::lock_guard<std::recursive_mutex> budgetLock(BackupStorageMutex());auto records=ReadBackupLedger(job.destination);for(auto& path:job.files){if(app.stopping)break;auto candidate=std::find_if(job.backups.begin(),job.backups.end(),[&](auto& c){return c.path==path;});bool unchanged=false;try{unchanged=candidate!=job.backups.end()&&candidate->sourceKey==ThumbnailCache::Key(path)&&(SameFolderAddress(fs::path(path).parent_path().wstring(),job.path)||fs::path(path).parent_path()==BackupStorageFolder(job.destination));}catch(...){}
                    std::wstring reason; if(unchanged&&RecycleBackup(path, &reason)){result.files.push_back(path);records.erase(std::remove_if(records.begin(),records.end(),[&](auto& e){return Same(e.path,path);}),records.end());}else { ++result.failures; result.text += fs::path(path).filename().wstring() + L"：" + (unchanged ? reason : L"一覧取得後に変更・削除されたか、削除対象フォルダーと一致しません。") + L"\r\n"; }}WriteBackupLedger(job.destination,records);
            }else if(job.kind==9)result.text=PruneBackups(job.path,job.backupLimit,job.destination);
            else if(job.kind==15)result.text=MigrateBackups(job.destination);
        }catch(const winrt::hresult_error& e){result.error=ErrorText(e.code());}catch(const std::exception& e){result.error=winrt::to_hstring(e.what()).c_str();}Deliver(std::move(result));
    }factory.Reset();if(SUCCEEDED(initialized))RoUninitialize();
}

void SortFiles(std::vector<std::wstring>& files,int mode,const std::function<bool()>& active){
    ++app.sortPasses;
    if(mode<0||mode>3)throw std::runtime_error("Invalid sort mode");
    struct Entry{std::wstring path,name;ULONGLONG created=0;bool valid=false;};std::vector<Entry> entries;entries.reserve(files.size());
    for(auto& file:files){if(active&&!active())return;Entry e;e.path=file;e.name=fs::path(file).filename().wstring();if(mode>=2){WIN32_FILE_ATTRIBUTE_DATA data{};e.valid=GetFileAttributesExW(file.c_str(),GetFileExInfoStandard,&data)!=FALSE;if(e.valid)e.created=(ULONGLONG(data.ftCreationTime.dwHighDateTime)<<32)|data.ftCreationTime.dwLowDateTime;}entries.push_back(std::move(e));}
    auto name=[](const Entry& a,const Entry& b){int n=_wcsicmp(a.name.c_str(),b.name.c_str());if(!n)n=wcscmp(a.name.c_str(),b.name.c_str());if(!n)n=wcscmp(a.path.c_str(),b.path.c_str());return n;};
    size_t comparisons=0;std::stable_sort(entries.begin(),entries.end(),[&](auto& a,auto& b){if(active&&!(++comparisons%256)&&!active())throw MdbReadCancelled();if(mode<2)return mode==0?name(a,b)<0:name(a,b)>0;if(a.valid!=b.valid)return a.valid;if(a.valid&&a.created!=b.created)return mode==2?a.created<b.created:a.created>b.created;return name(a,b)<0;});
    if(active&&!active())return;for(size_t i=0;i<entries.size();++i)files[i]=std::move(entries[i].path);
}
void RequestSort(int mode){
    if(mode<0||mode>3||app.saving||app.backupBusy||app.folderPending||app.batchLoading)return;

    FlushSelectionUpdate();if(!GuardTransition([mode]{RequestSort(mode);},true))return;
    CancelSearch();app.editing=false;UpdateEditorControls();Layout();
    if(app.allFiles.empty()){app.categoryMode=0;app.sortMode=mode;SaveSettings();return;}
    Job job{12,app.generation};job.sortMode=mode;job.searchGeneration=app.searchGeneration;job.files=app.allFiles;job.destinations=app.files;
    app.sorting=true;app.mdb.SetDisplayBusy(true);EnableWindow(app.list,FALSE);UpdateEditorControls();SetActivity(L"並べ替え中…");Queue(std::move(job));
}

// Narrow integration check for display reuse; synthetic input and DB only.
void RunDisplayReuseTests(const fs::path& fixture,std::ostream& report){
    auto check=[&](bool ok,const char* label){report<<(ok?"PASS: ":"FAIL: ")<<label<<std::endl;if(!ok)throw std::runtime_error(label);};
    auto wait=[&](auto ready){auto end=GetTickCount64()+20000;while(!ready()){if(GetTickCount64()>end)throw std::runtime_error("display reuse timeout");MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}Sleep(5);}};
    auto root=AppDirectory()/(L"display-reuse-"+std::to_wstring(GetTickCount64()));auto photos=root/L"photos";fs::create_directories(photos);
    for(int i=0;i<3;++i)fs::copy_file(fixture,photos/(L"0"+std::to_wstring(i)+L".png"));
    app.autoThumbnails=false;app.mdbEnabled=false;app.categoryMode=0;app.sortMode=0;
    OpenFolder(photos.wstring());wait([&]{return !app.folderPending&&app.files.size()==3&&ThumbnailsReady()&&app.thumbnailActive==0;});
    ListView_SetItemState(app.list,1,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);FlushSelectionUpdate();wait([&]{return app.metadataReady;});
    auto selected=app.files[1];auto slot=app.itemSlots[1];auto jobs=app.thumbnailJobsIssued;auto stale=ThumbnailJob(1);jobs=app.thumbnailJobsIssued;
    RequestSort(1);wait([&]{return !app.sorting&&fs::path(app.files.front()).filename()==L"02.png";});
    check(app.thumbnailJobsIssued==jobs&&ThumbnailsReady(),"sort reuses displayed thumbnails without new requests");
    check(app.selected>=0&&Same(app.files[app.selected],selected)&&app.itemSlots[app.selected]==slot,"sort retains selection and its image-list slot");
    Result late;late.job=stale;late.pixels={4,4,std::vector<BYTE>(64,255)};{std::lock_guard<std::mutex> lock(app.mutex);app.results.push_front(std::move(late));}Results();
    check(stale.cancelled->load()&&app.itemSlots[app.selected]==slot&&app.thumbnailDone[app.selected],"old generation result cannot replace a retained thumbnail");
    {std::ofstream out(fs::path(selected),std::ios::binary|std::ios::app);out.put('\0');}
    app.deferThumbnails=true;CommitDisplay(app.files,selected,false,true);app.deferThumbnails=false;
    auto changed=std::find(app.files.begin(),app.files.end(),selected)-app.files.begin();
    check(!app.thumbnailDone[changed]&&app.itemSlots[changed]<0,"changed source does not reuse stale image pixels");
    jobs=app.thumbnailJobsIssued;app.sorting=true;app.categoryMode=1;SendMessageW(app.window,WM_TIMER,ThumbnailTimer,0);
    check(app.thumbnailJobsIssued==jobs&&!app.thumbnailRequests[changed],"delayed thumbnail timer stays suppressed while flat category preparation is pending");
    jobs=app.thumbnailJobsIssued;CancelSearch();SendMessageW(app.window,WM_TIMER,ThumbnailTimer,0);wait([&]{return ThumbnailsReady()&&app.thumbnailActive==0;});
    check(app.thumbnailJobsIssued==jobs+1&&!app.thumbnailFailed[changed],"cancelling preparation resumes only the changed source request");
    app.deferThumbnails=true;CommitDisplay(app.files,selected);app.deferThumbnails=false;app.sorting=true;app.categoryMode=1;
    Result failure;failure.job={13,app.generation};failure.job.searchGeneration=app.searchGeneration;failure.error=L"synthetic category failure";{std::lock_guard<std::mutex> lock(app.mutex);app.results.push_front(std::move(failure));}Results();
    wait([&]{return !app.sorting&&ThumbnailsReady()&&app.thumbnailActive==0;});check(!app.thumbnailFailed[0]&&!app.thumbnailFailed[1]&&!app.thumbnailFailed[2],"category failure resumes thumbnails in the fallback flat list");app.categoryMode=0;
    app.mdbEnabled=true;app.mdb.Configure(root/L"MetadataDB",{true,0,100},[](const std::wstring& path){MdbRecord row;row.path=path;row.terms={{0,L"test-tag",L"test-tag"}};return row;},{});app.mdb.ConfigureAutomatic(false,0);app.mdb.WaitIdle();
    for(auto& path:app.allFiles)app.mdb.Read(path);auto parsed=app.mdb.Status().parsed;
    auto sorts=app.sortPasses.load();jobs=app.thumbnailJobsIssued;RequestCategory(1);wait([&]{return !app.sorting&&!app.searching&&ListView_IsGroupViewEnabled(app.list);});
    check(app.sortPasses==sorts+1,"search-to-category transition sorts only once");
    check(app.thumbnailJobsIssued==jobs&&app.wantedItems.empty(),"temporary flat list issues no thumbnail jobs before collapsed categories");
    check(ListView_GetGroupCount(app.list)==1&&app.mdb.Status().parsed==parsed,"existing MDB records remain reusable");
    auto picked=SelectedFiles();check(std::find(picked.begin(),picked.end(),selected)!=picked.end(),"category transition retains selected physical source");
    RequestCategory(1);RequestSort(0);wait([&]{return !app.sorting&&!app.searching&&app.categoryMode==0;});
    check(fs::path(app.files.front()).filename()==L"00.png"&&!ListView_IsGroupViewEnabled(app.list),"new sort cancels category transition and wins display mode");
    sorts=app.sortPasses.load();app.categoryMode=1;auto reversed=app.allFiles;std::reverse(reversed.begin(),reversed.end());StartCategory(reversed,L"");wait([&]{return !app.sorting;});
    check(app.sortPasses==sorts+1&&ListView_IsGroupViewEnabled(app.list),"direct unsorted category input still sorts");
    check(app.mdb.Status().parsed==parsed&&!app.deferThumbnails&&!app.categoryCommitting,"cancellation preserves committed MDB and transition guards reset");
    report<<"ARTIFACTS "<<root.string()<<std::endl;
}
