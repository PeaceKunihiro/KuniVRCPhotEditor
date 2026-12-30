void RunThumbnailLimitChecks(std::ostream& report){
    auto check=[&](bool ok,const char* name){report<<(ok?"PASS: ":"FAIL: ")<<name<<std::endl;if(!ok)throw std::runtime_error(name);};
    check(!mylist::MemoryBudgetLow(100,89)&&mylist::MemoryBudgetLow(100,90)&&mylist::MemoryBudgetLow(100,91),"shared RAM warning at 11/10/9 percent remaining");
    const auto original=app.visibleThumbnailCount;
    for(int count:{2047,2048,2049}){
        app.visibleThumbnailCount=count;Counts();
        check((Text(app.status).find(L"超えた分は表示しません")!=std::wstring::npos)==(count>=2048),"status warning at 2047/2048/2049 visible images");
    }
    app.visibleThumbnailCount=original;
    int slots=0;size_t bytes=0;
    auto images=CreateThumbnailsForBudget(64,500,slots,bytes);
    auto tile=Thumbnail({},64);
    bool large=images&&tile&&slots==2048&&ImageList_GetImageCount(images)==2049&&
       bytes<500000000&&ImageList_Replace(images,2048,tile,nullptr);
    if(tile)DeleteObject(tile);
    if(images)ImageList_Destroy(images);
    check(large,"native image list allocates 2048 slots plus the placeholder");
    check(SlotsForBudget(16000000,64)<ThumbnailSlots&&SlotsForBudget(100000000,256)<ThumbnailSlots,"budget still limits small and large thumbnails");
    const int old=app.cacheMB;
    const bool suppressed=app.suppressMemoryWarning;
    app.suppressMemoryWarning=false;
    app.memoryWarningShown=true;
    check(!mylist::EnsureMemory(app.window,0)&&app.cacheMB==old,"shared warning stays suppressed after display");
    app.memoryWarningShown=false;
    app.suppressMemoryWarning=suppressed;
    check(ParseViewerSettings("{\"version\":4,\"thumbnailCacheMB\":2147}").cacheMB==2147,"2147 MB survives settings load");
    auto previous=app.thumbs;
    ChangeCacheLimit(120);
    std::ifstream saved(app.settings,std::ios::binary);
    std::string settings((std::istreambuf_iterator<char>(saved)),{});
    check(app.cacheMB==120&&app.thumbs!=previous&&ParseViewerSettings(settings).cacheMB==120,"approved budget rebuilds the list and persists to disk");
}
