#include "ViewerRuntime.h"
#include "WebPFixtures.h"
#include "CacheExchange.h"
#include <future>
void CaptureV0412Ui(const fs::path&,HWND);
namespace {
void WriteRecoveryImage(IWICImagingFactory* factory,const fs::path& path,const GUID& container){
    ComPtr<IWICStream> stream;winrt::check_hresult(factory->CreateStream(&stream));winrt::check_hresult(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> encoder;winrt::check_hresult(factory->CreateEncoder(container,nullptr,&encoder));winrt::check_hresult(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;winrt::check_hresult(encoder->CreateNewFrame(&frame,nullptr));winrt::check_hresult(frame->Initialize(nullptr));winrt::check_hresult(frame->SetSize(96,72));auto format=GUID_WICPixelFormat24bppBGR;winrt::check_hresult(frame->SetPixelFormat(&format));
    std::vector<BYTE> pixels(96*72*3);for(size_t i=0;i<pixels.size();i+=3){pixels[i]=BYTE(40+i%170);pixels[i+1]=170;pixels[i+2]=70;}
    winrt::check_hresult(frame->WritePixels(72,96*3,UINT(pixels.size()),pixels.data()));winrt::check_hresult(frame->Commit());winrt::check_hresult(encoder->Commit());
}
}
int DiskStartupTest(){
    auto root=AppDirectory();
    std::ofstream report(root/L"disk-startup-result.txt");
    auto check=[&](bool ok,const char* text){
        if(!ok)throw std::runtime_error(text);
        report<<"PASS: "<<text<<std::endl;
    };
    std::atomic<bool> paused=false,resume=false;
    CacheExchangeProgress exchange;
    std::future<void> transfer;
    struct ResumeScan {
        std::atomic<bool>& resume;
        ~ResumeScan(){resume=true;app.disk.WaitIdle();app.disk.afterScanBatch={};}
    } release{resume};
    auto wait=[&](const auto& ready){
        const auto deadline=GetTickCount64()+5000;
        while(!ready()){
            if(GetTickCount64()>=deadline)throw std::runtime_error("disk startup fixture timeout");
            MSG message{};
            while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){
                TranslateMessage(&message);DispatchMessageW(&message);
            }
            Sleep(5);
        }
    };
    try{
        app.disk.WaitIdle();
        auto cold=root/L"startup-test-cache";
        auto second=root/L"startup-import-cache";
        auto photos=root/L"photos";fs::create_directories(photos);
        auto sharePhotos=root/L"share-photos";fs::create_directories(sharePhotos);
        auto work=root/L"exchange";fs::create_directories(work);
        ComPtr<IWICImagingFactory> factory;
        winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
        auto photo=photos/L"visible.png";WriteRecoveryImage(factory.Get(),photo,GUID_ContainerFormatPng);
        auto sharePhoto=sharePhotos/L"share.png";fs::copy_file(photo,sharePhoto);
        ThumbnailSource shareSource(sharePhoto.wstring());
        auto digest=shareSource.Digest();
        const auto visibleKey=ThumbnailCache::Key(photo.wstring())+L"|256x256|v2";
        std::vector<std::wstring> keys;
        Pixels seed{4,4,std::vector<BYTE>(64,91)},actual;
        {
            DiskThumbnailCache disk;
            disk.Configure(cold,{true,128ull*1024*1024});disk.WaitIdle();
            for(int i=0;i<80;++i){
                auto path=(root/(L"seed-"+std::to_wstring(i)+L".png")).wstring();
                keys.push_back(path+L"|1|0|256x256|v2");
                if(!disk.Put(keys.back(),path,seed,true))throw std::runtime_error("fixture cache seed failed");
            }
            fs::copy(cold,second,fs::copy_options::recursive);
            check(disk.Put(shareSource.key+L"|256x256|v2",sharePhoto.wstring(),seed,true,&digest),
                "fixture contains a real shareable photo");
        }
        auto unrelated=cold/L"keep.txt";
        std::ofstream(unrelated)<<"keep";
        app.disk.afterScanBatch=[&]{
            if(resume)return;
            paused=true;
            const auto deadline=GetTickCount64()+15000;
            while(!resume&&GetTickCount64()<deadline)Sleep(1);
        };
        app.diskCache=true;app.diskCacheVisits=2;
        auto ledger=AppDataFile(root,L"backups.json");
        DiskThumbnailCache::Config config{true,128ull*1024*1024,30,2,false,{},ledger};
        app.disk.Configure(cold,config);
        wait([&]{return paused.load();});
        auto published=std::find_if(keys.begin(),keys.end(),[](const auto& key){
            return app.disk.Probe(key)==DiskThumbnailCache::Presence::Present;
        });
        check(app.disk.Indexing()&&published!=keys.end()&&app.disk.Get(*published,actual,false)&&actual.data==seed.data,
            "a published thumbnail is readable while the remaining index is paused");
        check(app.disk.GetStatus().entries<keys.size()&&app.disk.Probe(visibleKey)==DiskThumbnailCache::Presence::Pending,
            "an unpublished key is pending rather than missing");
        app.disk.Visit(photos.wstring());app.disk.Visit(photos.wstring());
        check(!app.disk.Put(visibleKey,photo.wstring(),seed,true),"disk writes are refused while capacity is incomplete");
        bool exportGuard=false,backupGuard=false;
        try{app.disk.StoredKeys();}catch(const std::runtime_error&){exportGuard=true;}
        try{app.disk.EnsureBackupSpace(photo.wstring());}catch(const std::runtime_error&){backupGuard=true;}
        check(exportGuard&&backupGuard,"export and AB capacity checks refuse a partial inventory");
        ShowWindow(app.window,SW_SHOWNOACTIVATE);
        OpenFolder(photos.wstring());
        wait([&]{return !app.folderPending&&app.files.size()==1&&ThumbnailsReady();});
        check(app.disk.Indexing()&&!app.thumbnailFailed[0]&&app.itemSlots[0]>=0,
            "normal gallery displays uncached pixels from the original before the disk index completes");
        bool pendingLabel=false;
        ShowDiskCacheDialog([&](HWND h){
            pendingLabel=Text(GetDlgItem(h,2110)).find(L"集計中")!=std::wstring::npos;
            SendMessageW(h,WM_COMMAND,IDCANCEL,0);
        });
        check(pendingLabel,"cache settings identify an incomplete inventory without displaying a partial total");
        StartManualCache(false);
        check(app.manualCacheActive&&!app.manualCacheWaiting&&app.manualCacheCursor==0,
            "the manual cache command accepts the folder and waits without counting skipped files");
        auto fingerprint=MetadataFingerprint(photo.wstring());
        MetadataEdit edit;edit.actions[1]=EditAction::Set;edit.values[1]=L"AB readiness test";
        bool backupPending=false;
        try{SaveMetadataOverwrite(photo.wstring(),fingerprint,edit,true,10,ledger);}
        catch(const BackupCachePending&){backupPending=true;}
        check(backupPending&&MetadataFingerprint(photo.wstring())==fingerprint&&
            !fs::exists(BackupStorageFolder(ledger))&&!fs::exists(ledger),
            "AB overwrite returns preparation status before writing the original, backup, or ledger");
        CacheExchangeOptions options{sharePhotos,root/L"shared.kpecache",work,true,false,false};
        auto exportCache=[&]{
            transfer=std::async(std::launch::async,[&exchange,options]{
                winrt::init_apartment();
                struct Apartment {~Apartment(){winrt::uninit_apartment();}} apartment;
                ExportCachePackage(options,app.disk,app.mdb,{},exchange);
            });
        };
        auto waitingForDisk=[&]{return exchange.Phase()==L"ディスクキャッシュを集計中…";};
        exportCache();wait(waitingForDisk);
        exchange.cancel=true;
        wait([&]{return transfer.wait_for(std::chrono::seconds(0))==std::future_status::ready;});
        bool cancelled=false;
        try{transfer.get();}catch(const std::runtime_error&){cancelled=true;}
        check(cancelled&&app.disk.Indexing()&&!fs::exists(options.package),
            "cancelling a waiting export creates no partial package");
        exchange.cancel=false;exchange.Phase(L"準備中");
        exportCache();wait(waitingForDisk);
        resume=true;
        wait([&]{return transfer.wait_for(std::chrono::seconds(0))==std::future_status::ready&&!app.manualCacheActive;});
        transfer.get();
        check(fs::exists(options.package)&&exchange.entries==1&&app.manualDiskCount==1&&app.manualCacheCursor==1,
            "export and manual fill resume with complete counts");
        SaveMetadataOverwrite(photo.wstring(),fingerprint,edit,true,10,ledger);
        auto backups=ReadBackupLedger(ledger);
        check(backups.size()==1&&backups.front().sourceFingerprint==fingerprint&&
            InspectEditable(photo.wstring()).values[1]==edit.values[1],
            "retry after readiness preserves the original in one AB backup and applies the change");

        app.disk.WaitIdle();paused=false;resume=false;
        std::ofstream(second/L"keep.txt")<<"keep";
        app.disk.Configure(second,config);
        wait([&]{return paused.load();});
        exchange.Phase(L"準備中");exchange.entries=0;exchange.disk=0;
        transfer=std::async(std::launch::async,[&exchange,options]{
            winrt::init_apartment();
            struct Apartment {~Apartment(){winrt::uninit_apartment();}} apartment;
            ImportCachePackage(options,app.disk,app.mdb,nullptr,exchange);
        });
        wait(waitingForDisk);
        app.disk.Clear();
        wait([&]{return transfer.wait_for(std::chrono::seconds(0))==std::future_status::ready;});
        bool changed=false;
        try{transfer.get();}catch(const std::runtime_error&){changed=true;}
        check(changed&&exchange.entries==0&&exchange.disk==0,
            "clear cancels a waiting import before it writes any entries");
        resume=true;app.disk.WaitIdle();
        bool ownedExists=false;
        for(const auto& item:fs::directory_iterator(second))if(item.path().extension()==L".dtc")ownedExists=true;
        check(!app.disk.Indexing()&&app.disk.GetStatus().entries==0&&fs::exists(second/L"keep.txt")&&
            !fs::exists(second/L"entries.idx")&&
            !ownedExists,
            "clear cancels the old scan and removes even unpublished cache files");
        check(app.disk.Put(visibleKey,photo.wstring(),seed,true)&&app.disk.Get(visibleKey,actual,false),
            "normal disk writes resume after the new inventory is complete");
        report<<"ALL PASSED"<<std::endl;return 0;
    }catch(const std::exception& error){report<<"FAIL: "<<error.what()<<std::endl;}
    catch(const winrt::hresult_error& error){report<<"FAIL: "<<winrt::to_string(error.message())<<std::endl;}
    return 1;
}
void RunDiskIndexTests(const fs::path& root,std::ostream& report){
    const auto folder=root/(L"disk-index-"+std::to_wstring(GetTickCount64()));
    const auto cache=folder/L"cache", spare=folder/L"spare", index=cache/L"entries.idx";
    fs::create_directories(folder);
    const DiskThumbnailCache::Config config{true,128ull*1024*1024};
    auto check=[&](bool ok,const char* text){
        if(!ok)throw std::runtime_error(text);
        report<<"PASS: "<<text<<std::endl;
    };
    auto photo=[&](wchar_t name){return (folder/(std::wstring(1,name)+L".png")).wstring();};
    auto key=[&](wchar_t name){return photo(name)+L"|17|0|256x256|v2";};
    const Pixels initial{4,4,std::vector<BYTE>(64,91)},replaced{4,4,std::vector<BYTE>(64,73)};
    SourceDigest digest{};digest.front()=42;
    auto open=[&](DiskThumbnailCache& disk,size_t& headers){
        disk.onHeaderRead=[&headers]{++headers;};
        disk.Configure(cache,config);disk.WaitIdle();
    };
    auto fileFor=[&](const DiskThumbnailCache& disk,const fs::path& base,wchar_t name){
        auto entry=std::find_if(disk.entries.begin(),disk.entries.end(),[&](const auto& row){return row.second.key==key(name);});
        if(entry==disk.entries.end())throw std::runtime_error("test disk filename missing");
        return base/entry->first;
    };
    fs::path removed,changed,added;
    {
        DiskThumbnailCache disk;
        disk.Configure(cache,config);disk.WaitIdle();
        for(wchar_t name:{L'a',L'b',L'c'})check(disk.Put(key(name),photo(name),initial,true,&digest),"cache entry stored");
        removed=fileFor(disk,cache,L'a');changed=fileFor(disk,cache,L'b');
        disk.Stop();
    }
    check(fs::is_regular_file(index)&&fs::file_size(index)>0,"clean shutdown saves a complete index");
    fs::remove(index);
    {
        size_t headers=0;
        DiskThumbnailCache disk;open(disk,headers);
        check(headers==3&&disk.GetStatus().entries==3&&fs::exists(index),"legacy cache rebuilds and saves its index");
    }
    {
        size_t headers=0;
        DiskThumbnailCache disk;open(disk,headers);
        Pixels held;
        check(headers==0&&disk.GetSource(L"c.png",17,digest,held)&&held.data==initial.data,
            "unchanged entries reopen without header I/O and retain the same-name lookup");
        disk.WaitIdle();
    }
    {
        DiskThumbnailCache disk;
        disk.Configure(spare,config);disk.WaitIdle();
        check(disk.Put(key(L'b'),photo(L'b'),replaced,true,&digest)&&disk.Put(key(L'd'),photo(L'd'),initial,true,&digest),
            "external replacement and addition fixtures prepared");
        added=fileFor(disk,spare,L'd');
        const auto previousTime=fs::last_write_time(changed);
        fs::copy_file(fileFor(disk,spare,L'b'),changed,fs::copy_options::overwrite_existing);
        fs::last_write_time(changed,previousTime+std::chrono::seconds(10));
        fs::remove(removed);
        fs::copy_file(added,cache/added.filename());
    }
    {
        size_t headers=0;
        DiskThumbnailCache disk;open(disk,headers);
        Pixels held;
        check(headers==2&&disk.GetStatus().entries==3&&disk.GetStatus().indexBytes==fs::file_size(index)&&
            disk.Probe(key(L'a'))==DiskThumbnailCache::Presence::Missing&&
            disk.Probe(key(L'd'))==DiskThumbnailCache::Presence::Present&&disk.Get(key(L'b'),held,false)&&held.data==replaced.data,
            "same-count and same-size edits read only added or changed headers and remove stale entries");
    }
    {
        std::fstream file(index,std::ios::in|std::ios::out|std::ios::binary);
        file.seekg(20);const char value=char(file.get()^1);file.seekp(20);file.put(value);
    }
    {
        size_t headers=0;
        DiskThumbnailCache disk;open(disk,headers);
        check(headers==3&&disk.GetStatus().entries==3,"a damaged index falls back to a complete header scan");
    }
    {
        size_t headers=0;
        DiskThumbnailCache disk;open(disk,headers);
        check(headers==0&&disk.GetStatus().entries==3,"a regenerated index is usable on the next start");
        auto oldSize=fs::file_size(index);
        HANDLE owner=CreateFileW((cache/L"entries.idx.lock").c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
        winrt::check_bool(owner!=INVALID_HANDLE_VALUE);
        struct CloseOwner {HANDLE value;~CloseOwner(){CloseHandle(value);}} lock{owner};
        check(disk.Put(key(L'e'),photo(L'e'),initial,true,&digest),"another cache entry is stored while the checkpoint is locked");
        disk.Stop();
        check(fs::file_size(index)==oldSize&&!fs::exists(cache/L"entries.idx.tmp"),"checkpoint contention keeps the previous index");
    }
    {
        size_t headers=0;
        DiskThumbnailCache disk;open(disk,headers);
        check(headers==1&&disk.GetStatus().entries==4,"restart reconciles a cache entry missing from the retained index");
        disk.Clear();disk.WaitIdle();
        check(disk.GetStatus().entries==0&&!fs::exists(index),"clear removes the saved entry index");
    }
}
int ThumbnailRecoveryTest(){
    auto root=AppDirectory();std::ofstream report(root/L"thumbnail-recovery-result.txt");
    auto check=[&](bool ok,const char* text){if(!ok)throw std::runtime_error(text);report<<"PASS: "<<text<<std::endl;};
    auto pump=[] {MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){if(!IsDialogMessageW(app.window,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}}};
    auto wait=[&](const std::function<bool()>& ready){auto until=GetTickCount64()+30000;while(!ready()){if(GetTickCount64()>until)throw std::runtime_error("thumbnail recovery timeout");MsgWaitForMultipleObjectsEx(0,nullptr,10,QS_ALLINPUT,MWMO_INPUTAVAILABLE);pump();}};
    auto visible=[&]{std::vector<int> indices;RECT client{};GetClientRect(app.list,&client);for(int i=app.wantedFirst;i<=app.wantedLast;++i){if(i<0||i>=int(app.files.size()))continue;RECT r{},intersection{};if(ListView_GetItemRect(app.list,i,&r,LVIR_BOUNDS)&&IntersectRect(&intersection,&r,&client))indices.push_back(i);}return indices;};
    auto displayed=[&]{auto indices=visible();if(indices.empty())return false;for(int i:indices){if(!app.thumbnailDone[i])return false;if(app.thumbnailFailed[i])continue;LVITEMW item{};item.mask=LVIF_IMAGE;item.iItem=i;if(!ListView_GetItem(app.list,&item)||item.iImage<=0||app.itemSlots[i]<0)return false;}return true;};
    auto move=[&](bool bottom){ListView_EnsureVisible(app.list,bottom?int(app.files.size())-1:0,FALSE);SendMessageW(app.list,WM_VSCROLL,bottom?SB_BOTTOM:SB_TOP,0);ScheduleThumbnails();};
    try{
        fs::create_directories(root/L"photos");ComPtr<IWICImagingFactory> factory;winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
        WriteRecoveryImage(factory.Get(),root/L"source.png",GUID_ContainerFormatPng);WriteRecoveryImage(factory.Get(),root/L"source.jpg",GUID_ContainerFormatJpeg);
        {std::ofstream file(root/L"source.webp",std::ios::binary);file.write(reinterpret_cast<const char*>(LosslessWebP),sizeof(LosslessWebP));}
        const wchar_t* extensions[]{L".png",L".jpg",L".webp"};for(int i=0;i<720;++i)fs::copy_file(root/(L"source"+std::wstring(extensions[i%3])),root/L"photos"/(std::to_wstring(1000+i)+extensions[i%3]));
        {std::ofstream file(root/L"photos"/L"1020-broken.png");file<<"invalid image";}
        app.layout=L"none";app.shellCollapsed=true;app.autoThumbnails=false;app.cacheMB=16;app.thumbnailWidth=128;SetWindowPos(app.window,nullptr,0,0,1000,620,SWP_NOMOVE|SWP_NOZORDER);Layout();ShowWindow(app.window,SW_SHOWNOACTIVATE);ApplyThumbnailSize(true);
        app.thumbnailDelayMs=45;OpenFolder((root/L"photos").wstring());wait([&]{return !app.folderPending&&app.files.size()==721;});Select(0);
        for(bool tile:{false,true}){
            app.hideFileNames=tile;ApplyThumbnailSize(true);ListView_SetItemState(app.list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);SetFocus(app.list);Select(0);move(false);wait([&]{return app.thumbnailActive>0;});size_t cancellations=0;
            for(int cycle=0;cycle<3;++cycle){
                std::vector<std::shared_ptr<std::atomic<bool>>> requests;for(auto& r:app.thumbnailRequests)if(r)requests.push_back(r);
                move(true);for(auto& r:requests)if(r->load())++cancellations;
                if(cycle==1){wait(displayed);check(displayed(),"bottom viewport resolves without folder reload");}
                move(false);wait(displayed);check(displayed()&&app.selected==0&&(ListView_GetItemState(app.list,0,LVIS_SELECTED)&LVIS_SELECTED)&&app.thumbnailDone[app.selected]&&app.itemSlots[app.selected]>=0,"returning during reads restores visible and natively selected thumbnails");
            }
            check(cancellations>0,"scrolling cancels in-flight or queued thumbnail requests");
            bool types[3]{};auto bg=ThemeBackground();for(int i:visible())if(!app.thumbnailFailed[i]){auto p=DisplayedThumbnail(i);bool painted=false;for(size_t k=0;k+3<p.data.size();k+=4)if(p.data[k]!=GetBValue(bg)||p.data[k+1]!=GetGValue(bg)||p.data[k+2]!=GetRValue(bg)){painted=true;break;}check(painted,"visible image-list slot contains pixels rather than a blank placeholder");for(int t=0;t<3;++t)if(Same(fs::path(app.files[i]).extension().wstring(),extensions[t]))types[t]=true;}
            check(types[0]&&types[1]&&types[2],"PNG JPEG and WebP render in this A or B layout");
            app.thumbnailDelayMs=0;
            auto invalidate=[&](int index){if(auto r=app.thumbnailRequests[index])r->store(true);app.thumbnailRequests[index].reset();app.thumbnailDone[index]=app.thumbnailFailed[index]=false;app.thumbnailRegisterAttempts[index]=0;LVITEMW item{};item.mask=LVIF_IMAGE;item.iItem=index;item.iImage=0;ListView_SetItem(app.list,&item);};
            int target=0;invalidate(target);auto old=ThumbnailJob(target),current=ThumbnailJob(target);Result stale;stale.job=old;stale.pixels={4,4,std::vector<BYTE>(64,120)};
            {std::lock_guard<std::mutex> lock(app.mutex);app.results.push_front(std::move(stale));}Results();check(app.thumbnailRequests[target]==current.cancelled&&!app.thumbnailDone[target],"late old result cannot clear or complete a replacement request");old.cancelled->store(true);
            int attempts=0;app.thumbnailRegistrationAllowed=[&](int index,int stage){if(index!=target||stage!=0)return true;check(!app.thumbnailDone[index],"completion remains false until registration succeeds");return ++attempts>2;};
            Result retry;retry.job=current;retry.pixels={4,4,std::vector<BYTE>(64,120)};{std::lock_guard<std::mutex> lock(app.mutex);app.results.push_front(std::move(retry));}Results();check(!app.thumbnailDone[target]&&!app.thumbnailRequests[target],"failed registration releases only its own request before retry");wait([&]{return app.thumbnailDone[target];});check(attempts==3&&!app.thumbnailFailed[target]&&app.itemSlots[target]>=0,"bitmap failure retries twice and then registers successfully");
            invalidate(target);attempts=0;app.thumbnailRegistrationAllowed=[&](int index,int stage){if(index!=target||stage!=1)return true;check(!app.thumbnailDone[index],"image-list failure does not mark completion early");++attempts;return false;};ScheduleThumbnails();wait([&]{return app.thumbnailDone[target];});check(attempts==3&&app.thumbnailFailed[target]&&!app.thumbnailRequests[target],"persistent image-list failure stops after three attempts with an error");
            CaptureV0412Ui(root/(tile?L"B-registration-error.png":L"A-registration-error.png"),app.window);
            invalidate(target);attempts=0;app.thumbnailRegistrationAllowed=[&](int index,int stage){if(index!=target||stage!=2)return true;check(!app.thumbnailDone[index],"list-item failure does not mark completion early");return ++attempts>1;};ScheduleThumbnails();wait([&]{return app.thumbnailDone[target];});check(attempts==2&&!app.thumbnailFailed[target]&&app.itemSlots[target]>=0,"list-item registration failure recovers on retry");app.thumbnailRegistrationAllowed={};wait(displayed);
            auto broken=std::find_if(app.files.begin(),app.files.end(),[](const auto& path){return fs::path(path).filename()==L"1020-broken.png";});int brokenIndex=int(broken-app.files.begin());check(brokenIndex<int(app.files.size())&&app.thumbnailDone[brokenIndex]&&app.thumbnailFailed[brokenIndex],"decode error reaches an explicit terminal state");
            CaptureV0412Ui(root/(tile?L"B-recovered.png":L"A-recovered.png"),app.window);app.thumbnailDelayMs=45;
        }
        app.thumbnailDelayMs=0;report<<"ALL PASSED\n";return 0;
    }catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;}catch(const winrt::hresult_error& e){report<<"FAIL HRESULT: "<<std::hex<<unsigned(e.code())<<std::endl;}catch(...){report<<"FAIL: unexpected error\n";}
    app.thumbnailDelayMs=0;app.thumbnailRegistrationAllowed={};return 1;
}
