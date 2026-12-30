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
    Result replaced;
    replaced.job = {JobKind::Thumbnail, app.generation, 0, app.selected, selected,
        L"", app.thumbnailGeneration};
    replaced.job.cancelled = std::make_shared<std::atomic<bool>>(false);
    replaced.job.sourceKey = L"old fingerprint";
    const auto previewRevision = app.previewRevision;
    { std::lock_guard<std::mutex> lock(app.mutex); app.results.push_front(std::move(replaced)); }
    Results();
    check(app.previewRevision == previewRevision && !app.previewFailed,
        "thumbnail result without request ownership cannot invalidate the current preview");
    {std::ofstream out(fs::path(selected),std::ios::binary|std::ios::app);out.put('\0');}
    app.deferThumbnails=true;CommitDisplay(app.files,selected,false,true);app.deferThumbnails=false;
    auto changed=std::find(app.files.begin(),app.files.end(),selected)-app.files.begin();
    check(!app.thumbnailDone[changed]&&app.itemSlots[changed]<0,"changed source does not reuse stale image pixels");
    jobs=app.thumbnailJobsIssued;app.sorting=true;app.categoryMode=1;SendMessageW(app.window,WM_TIMER,ThumbnailTimer,0);
    check(app.thumbnailJobsIssued==jobs&&!app.thumbnailRequests[changed],"delayed thumbnail timer stays suppressed while flat category preparation is pending");
    jobs=app.thumbnailJobsIssued;CancelSearch();SendMessageW(app.window,WM_TIMER,ThumbnailTimer,0);wait([&]{return ThumbnailsReady()&&app.thumbnailActive==0;});
    check(app.thumbnailJobsIssued==jobs+1&&!app.thumbnailFailed[changed],"cancelling preparation resumes only the changed source request");
    app.deferThumbnails=true;CommitDisplay(app.files,selected);app.deferThumbnails=false;app.sorting=true;app.categoryMode=1;
    Result failure;failure.job={JobKind::Category,app.generation};failure.job.searchGeneration=app.searchGeneration;failure.error=L"synthetic category failure";{std::lock_guard<std::mutex> lock(app.mutex);app.results.push_front(std::move(failure));}Results();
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
