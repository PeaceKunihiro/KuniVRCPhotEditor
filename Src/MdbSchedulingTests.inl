#include <winsqlite/winsqlite3.h>
#include <future>
// Small deterministic checks for cancellation, transaction preservation and
// foreground priority. No benchmarks or broad regression suite are run here.
int MdbSchedulingTest(){
    auto root=AppDirectory();std::ofstream report(root/L"mdb-scheduling-result.txt");
    auto check=[&](bool ok,const char* text){report<<(ok?"PASS: ":"FAIL: ")<<text<<std::endl;if(!ok)throw std::runtime_error(text);};
    auto wait=[&](const std::function<bool()>& done){auto end=GetTickCount64()+10000;while(!done()){MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}if(GetTickCount64()>end)throw std::runtime_error("MDB check timed out");Sleep(2);}};
    GUID id{};CoCreateGuid(&id);wchar_t name[40]{};StringFromGUID2(id,name,40);auto dir=root/(L"mdb-scheduling-"+std::wstring(name));fs::create_directories(dir);
    try{
        auto a=dir/L"a.png",b=dir/L"b.png",c=dir/L"c.png",d=dir/L"d.png";for(auto p:{a,b,c,d}){std::ofstream out(p);out<<"old";}
        std::atomic<bool> blockC{false},enteredC{false},releaseC{false};std::atomic<int> readsD{0};
        auto loader=[&](const std::wstring& path){
            if(path==d.wstring())++readsD;
            if(path==c.wstring()&&blockC.exchange(false)){enteredC=true;auto end=GetTickCount64()+5000;while(!releaseC&&GetTickCount64()<end)Sleep(2);}
            std::ifstream in(path);std::string bytes((std::istreambuf_iterator<char>(in)),{});MdbRecord r;r.text=winrt::to_hstring(bytes);r.peopleReady=true;r.terms={{0,r.text,r.text}};return r;
        };
        MetadataDb db;auto dbRoot=dir/L"db";db.Configure(dbRoot,{true,0,100},loader,{});db.WaitIdle();db.Read(a.wstring());db.Read(b.wstring());
        {std::ofstream out(a,std::ios::app);out<<" replacement";}
        bool cancelled=false;try{db.Read(a.wstring(),-1,true,true,[&]{return !fs::exists(dbRoot/L"mdb.sqlite-journal");});}catch(const MdbReadCancelled&){cancelled=true;}
        check(cancelled,"cancellation during a write rolls back transaction");
        sqlite3* sql=nullptr;check(sqlite3_open16((dbRoot/L"mdb.sqlite").c_str(),&sql)==SQLITE_OK,"open committed snapshot for verification");
        sqlite3_stmt* query=nullptr;sqlite3_prepare_v2(sql,"SELECT COUNT(*) FROM photos WHERE body='old'",-1,&query,nullptr);bool retained=sqlite3_step(query)==SQLITE_ROW&&sqlite3_column_int(query,0)==2;sqlite3_finalize(query);
        sqlite3_prepare_v2(sql,"SELECT COUNT(*) FROM items WHERE value='old'",-1,&query,nullptr);retained=retained&&sqlite3_step(query)==SQLITE_ROW&&sqlite3_column_int(query,0)==2;sqlite3_finalize(query);sqlite3_close(sql);
        check(retained,"previous complete records and terms survive incomplete replacement");check(db.Read(a.wstring()).text==L"old replacement","retry commits complete replacement");
        db.SetDisplayBusy(true);auto count=db.Status().buildsRequested;check(db.QueueBuild(dir.wstring(),{c.wstring(),d.wstring()},false),"manual build queued");db.QueueBuild(dir.wstring(),{c.wstring(),d.wstring()},false);
        check(db.Status().buildPaused&&db.Status().buildsRequested==count+1,"duplicate build coalesces and waits behind display work");
        db.Read(d.wstring(),-1,true,true);check(readsD==1,"foreground read runs while background build is paused");
        blockC=true;db.SetDisplayBusy(false);wait([&]{return enteredC.load();});db.SetDisplayBusy(true);releaseC=true;wait([&]{return !db.Status().working;});
        check(db.Status().buildDone==0&&db.Status().entries==3,"preempted background record is discarded and committed records remain");
        db.SetDisplayBusy(false);db.WaitIdle();auto completed=db.TakeBuildResults();check(completed.size()==1&&completed[0].done==2&&completed[0].saved==2,"background build resumes to completion");check(readsD==1,"foreground-built record is reused without duplicate parsing");db.Stop();

        auto photos=dir/L"photos";fs::create_directory(photos);auto res=FindResourceW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(2001),RT_RCDATA);
        for(auto n:{L"a.png",L"b.png",L"c.png"}){std::ofstream out(photos/n,std::ios::binary);out.write(static_cast<const char*>(LockResource(LoadResource(GetModuleHandleW(nullptr),res))),SizeofResource(GetModuleHandleW(nullptr),res));}
        ShowWindow(app.window,SW_SHOWNOACTIVATE);OpenFolder(photos.wstring());wait([&]{return !app.folderPending&&app.files.size()==3;});
        struct ReaderState{std::atomic<bool> block{true},entered{false},release{false};};auto state=std::make_shared<ReaderState>();auto& block=state->block;auto& entered=state->entered;auto& release=state->release;
        struct Release{std::atomic<bool>& flag;~Release(){flag=true;}} releaseGuard{release};
        auto uiLoader=[state](const std::wstring& path){if(state->block.exchange(false)){state->entered=true;auto end=GetTickCount64()+5000;while(!state->release&&GetTickCount64()<end)Sleep(2);}MdbRecord r;r.path=path;r.text=L"ready";r.peopleReady=true;r.terms={{0,L"tag",L"tag"},{3,L"wrld_test",L"world"}};return r;};
        app.mdbEnabled=true;auto uiRoot=dir/L"ui-db";app.mdb.Configure(uiRoot,{true,0,100},uiLoader,{});app.mdb.WaitIdle();GuiShellSelect(1);
        RequestCategory(1);wait([&]{return app.sorting&&entered.load();});auto old=app.currentSearchGeneration.load();check(IsWindowEnabled(app.searchButton),"stop button remains enabled during MDB classification");
        RequestSort(3);RequestCategory(4);RequestSort(0);RequestSort(1);check(app.currentSearchGeneration>old,"replacement requests invalidate old MDB generation");release=true;
        wait([&]{return !app.sorting&&!app.searching&&app.sortMode==1&&app.displayCategoryMode==0;});check(fs::path(app.allFiles.front()).filename()==L"c.png","latest sort wins over obsolete category results");
        app.mdb.SetDisplayBusy(true);app.mdb.Configure(uiRoot,{true,0,100},uiLoader,{});app.mdb.WaitIdle();for(auto& p:app.allFiles)app.mdb.Invalidate(p);block=true;entered=false;release=false;
        RequestCategory(2);wait([&]{return app.sorting&&entered.load();});GuiShellSelect(0);old=app.currentSearchGeneration;SendMessageW(app.searchButton,BM_CLICK,0,0);
        check(!app.sorting&&!app.searching&&app.currentSearchGeneration>old,"native stop button cancels running classification");release=true;
        auto before=app.mdb.Status().buildsRequested;app.memoryCache=false;app.diskCache=false;StartManualCache(false);
        check(app.mdb.Status().buildsRequested==before+1&&!app.manualCacheActive,"cache command starts MDB independently of thumbnail caches");
        app.mdbEnabled=false;before=app.mdb.Status().buildsRequested;StartManualCache(false);check(!app.mdbEnabled&&app.mdb.Status().buildsRequested==before,"disabled MDB is skipped without automatic enable");app.mdbEnabled=true;
        report<<"ALL PASSED"<<std::endl;return 0;
    }catch(const std::exception& e){CancelSearch();report<<"FAIL: "<<e.what()<<std::endl;return 1;}
}
