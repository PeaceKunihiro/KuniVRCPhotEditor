namespace {
bool CanRefreshFolder(){
    return !app.closing&&!app.folder.empty()&&!app.mylistView&&!GuiShellManaging()&&app.folderRefreshEnabled;
}

bool FolderRefreshBusy(){
    return app.folderPending||app.searching||app.sorting||app.editing||app.batchLoading||
        app.saving||app.backupBusy||app.draggingSplitter||GetCapture()==app.list||
        !IsWindowEnabled(app.window)||MdbSelectionBusy();
}

bool CurrentFolderRefresh(const Job& job){
    return CanRefreshFolder()&&job.generation==app.generation&&job.searchGeneration==app.searchGeneration&&
        job.folderRefreshRevision==app.folderRefreshRevision&&job.path==app.folder&&
        job.sortMode==app.sortMode&&job.categoryMode==(app.mdbEnabled?app.categoryMode:0)&&
        job.useMdb==app.mdbEnabled&&job.showBackupImages==app.showBackupImages&&
        job.metadataSearch==app.metadataSearch&&job.query==app.appliedQuery;
}

void ApplyFolderRefreshResult(Result result){
    auto& job=result.job;
    if(!CurrentFolderRefresh(job)||result.error.size()||job.destinations.empty())return;

    // The worker returns the updated folder inventory separately from the filtered display.
    app.allFiles=std::move(job.files);
    if(result.files.empty())return;

    FlushSelectionUpdate();
    auto preserve=app.selected>=0?app.files[app.selected]:std::wstring{};
    app.restoreSelection=SelectedFiles();
    if(job.categoryMode){
        CaptureCategoryState();
        if(job.categoryMode==2){
            app.personRecords=std::move(result.personRecords);
            if(!app.priorityPerson.empty())BuildPersonView(app.personRecords,app.idNames.Snapshot(),app.priorityPerson,result);
        }
        app.mdbRows=std::move(result.mdbRows);
    }
    app.categoryCommitting=job.categoryMode!=0;
    CommitDisplay(std::move(result.files),preserve,true);
    app.categoryCommitting=false;
}

void FinishFolderRefresh(Result result){
    app.folderRefreshPending=false;
    const auto now=GetTickCount64();
    if(app.folderRefreshDue&&app.folderRefreshDue<=now)app.folderRefreshDue=now+app.folderRefreshInterval;
    if(!CurrentFolderRefresh(result.job)||!result.error.empty()||result.job.destinations.empty())return;
    if(FolderRefreshBusy())app.folderRefreshResult=std::move(result);
    else ApplyFolderRefreshResult(std::move(result));
}

void TickFolderRefresh(
#ifdef KUNI_ENABLE_TESTS
std::optional<bool> simulatedRecording=std::nullopt
#endif
){
    if(
#ifdef KUNI_ENABLE_TESTS
!simulatedRecording.has_value()&&
#endif
!NormalApplicationLaunch())return;
    if(!CanRefreshFolder()){
        app.folderRefreshDue=0;
        app.folderRefreshResult.reset();
        return;
    }
    const auto now=GetTickCount64();
    const bool recording=
#ifdef KUNI_ENABLE_TESTS
simulatedRecording.has_value()?*simulatedRecording:
#endif
stage3::RecordingWithVrchat();
    const auto interval=recording?10000ULL:60000ULL*app.folderRefreshMinutes;
    if(!app.folderRefreshDue||interval!=app.folderRefreshInterval){
        app.folderRefreshInterval=interval;
        app.folderRefreshDue=now+interval;
    }
    if(app.folderRefreshResult&&!CurrentFolderRefresh(app.folderRefreshResult->job))app.folderRefreshResult.reset();
    if(FolderRefreshBusy())return;
    if(app.folderRefreshResult){
        auto result=std::move(*app.folderRefreshResult);
        app.folderRefreshResult.reset();
        ApplyFolderRefreshResult(std::move(result));
        return;
    }
    if(app.folderRefreshPending||now<app.folderRefreshDue)return;

    Job job{FolderRefreshJob,app.generation};
    job.path=app.folder;
    job.files=app.allFiles;
    job.query=app.appliedQuery;
    job.metadataSearch=app.metadataSearch;
    job.useMdb=app.mdbEnabled;
    job.showBackupImages=app.showBackupImages;
    job.sortMode=app.sortMode;
    job.categoryMode=job.useMdb?app.categoryMode:0;
    job.searchGeneration=app.searchGeneration;
    job.folderRefreshRevision=app.folderRefreshRevision;
    if(!job.query.empty()||job.categoryMode)for(const auto& path:app.files)if(!app.folderItems.count(path))job.destinations.push_back(path);
    if(job.categoryMode==2)job.existingPersonRecords=app.personRecords;
    else if(job.categoryMode)job.existingCategoryRows=app.mdbRows;
    Queue(std::move(job));
    app.folderRefreshPending=true;
    app.folderRefreshDue=now+interval;
}

void FolderRefreshSettingsChanged(){
    ++app.folderRefreshRevision;
    app.folderRefreshDue=0;
    app.folderRefreshResult.reset();
}
}
