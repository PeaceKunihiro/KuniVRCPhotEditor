#include "ViewerRuntime.h"
#include "CacheExchange.h"
#include <winsqlite/winsqlite3.h>
#include <fstream>
#include <winioctl.h>
namespace {
void Sql(const fs::path& file,const char* text){sqlite3* db=nullptr;winrt::check_bool(sqlite3_open16(file.c_str(),&db)==SQLITE_OK);int rc=sqlite3_exec(db,text,nullptr,nullptr,nullptr);sqlite3_close_v2(db);if(rc!=SQLITE_OK)throw std::runtime_error("test SQL");}
int64_t Count(const fs::path& file,const char* text){sqlite3* db=nullptr;sqlite3_stmt* q=nullptr;winrt::check_bool(sqlite3_open16(file.c_str(),&db)==SQLITE_OK);winrt::check_bool(sqlite3_prepare_v2(db,text,-1,&q,nullptr)==SQLITE_OK&&sqlite3_step(q)==SQLITE_ROW);auto value=sqlite3_column_int64(q,0);sqlite3_finalize(q);sqlite3_close(db);return value;}
SourceDigest Hash(const fs::path& path){ThumbnailSource source(path.wstring());return source.Digest();}
Pixels Fixture(const fs::path& path){
    ComPtr<IWICImagingFactory> factory;winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
    ComPtr<IWICStream> stream;winrt::check_hresult(factory->CreateStream(&stream));winrt::check_hresult(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> encoder;winrt::check_hresult(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));winrt::check_hresult(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));ComPtr<IWICBitmapFrameEncode> frame;winrt::check_hresult(encoder->CreateNewFrame(&frame,nullptr));winrt::check_hresult(frame->Initialize(nullptr));winrt::check_hresult(frame->SetSize(16,12));auto format=GUID_WICPixelFormat24bppBGR;winrt::check_hresult(frame->SetPixelFormat(&format));std::vector<BYTE> bytes(16*12*3);for(size_t i=0;i<bytes.size();++i)bytes[i]=BYTE(i*31);winrt::check_hresult(frame->WritePixels(12,48,UINT(bytes.size()),bytes.data()));winrt::check_hresult(frame->Commit());winrt::check_hresult(encoder->Commit());frame.Reset();encoder.Reset();stream.Reset();
    ComPtr<IWICBitmapDecoder> decoder;winrt::check_hresult(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder));ComPtr<IWICBitmapFrameDecode> decoded;winrt::check_hresult(decoder->GetFrame(0,&decoded));return Decode(factory.Get(),decoded.Get(),256,256);
}
void Sparse(const fs::path& path,uint64_t size){HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);winrt::check_bool(file!=INVALID_HANDLE_VALUE);DWORD n=0;DeviceIoControl(file,FSCTL_SET_SPARSE,nullptr,0,nullptr,0,&n,nullptr);LARGE_INTEGER end{};end.QuadPart=size;bool ok=SetFilePointerEx(file,end,nullptr,FILE_BEGIN)&&SetEndOfFile(file);CloseHandle(file);winrt::check_bool(ok);}
struct Stores {
    fs::path path;DiskThumbnailCache disk;MetadataDb mdb;IdNameStore names;std::atomic<int> reads{0};
    explicit Stores(const fs::path& root):path(root){fs::create_directories(root);disk.Configure(root/L"disk",{true,128ull*1024*1024});mdb.Configure(root/L"mdb",{true,0,100},[this](const std::wstring& file){++reads;return ReadMdbSource(file);},{});disk.WaitIdle();mdb.WaitIdle();names.Load(root/L"names.json");}
};
}
void RunCacheExchangeTests(const fs::path& root,std::ostream& report){
    auto check=[&](bool ok,const char* text){if(!ok)throw std::runtime_error(text);report<<"PASS: "<<text<<std::endl;};
    auto base=root/(L"cache-exchange-"+std::to_wstring(GetTickCount64()));
    auto photos=base/L"source",target=base/L"target",work=base/L"work";fs::create_directories(photos/L"A");fs::create_directories(photos/L"B");fs::create_directories(target/L"A");fs::create_directories(target/L"B");fs::create_directories(work);
    auto a=photos/L"A"/L"写真.PNG",b=photos/L"B"/L"写真.PNG";auto pixels=Fixture(a);fs::copy_file(a,b);auto sha=Hash(a);auto aKey=ThumbnailCache::Key(a.wstring())+L"|256x256|v2",bKey=ThumbnailCache::Key(b.wstring())+L"|256x256|v2";
    Stores source(base/L"source-data");
    check(source.disk.Put(aKey,a.wstring(),pixels,true)&&source.disk.Put(bKey,b.wstring(),pixels,true,&sha),"source legacy and SHA-bound disk fixtures");
    source.mdb.Read(a.wstring());source.mdb.Read(b.wstring());auto before=Hash(a);
    IdNameTable names{{L"usr_12345678-abcd-1234-abcd-123456789abc",L"移行元"},{L"wrld_12345678-abcd-1234-abcd-123456789abc",L"追加名"}};
    CacheExchangeOptions options{photos,base/L"キャッシュ.kpecache",work,true,true,true};
    CacheExchangeProgress exported;ExportCachePackage(options,source.disk,source.mdb,names,exported);
    check(exported.entries==2&&Count(options.package,"SELECT COUNT(*) FROM assets")==1,"relative paths and content deduplication are exported");
    check(Count(options.package,"PRAGMA user_version")==1&&Count(source.path/L"mdb"/L"mdb.sqlite","PRAGMA user_version")==1,"native MDB schema version remains backward readable");
    check(Count(source.path/L"mdb"/L"mdb.sqlite","SELECT COUNT(*) FROM photo_content")==2,"freshly verified metadata remembers source SHA");
    check(Hash(a)==before&&Hash(b)==sha,"export never modifies original images");
    for(auto& pair:{std::make_pair(a,target/L"A"/L"写真.PNG"),std::make_pair(b,target/L"B"/L"写真.PNG")})fs::copy_file(pair.first,pair.second);
    {HANDLE f=CreateFileW((target/L"A"/L"写真.PNG").c_str(),FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);winrt::check_bool(f!=INVALID_HANDLE_VALUE);SYSTEMTIME t{2001,1,0,2,3,4,5,0};FILETIME created{};winrt::check_bool(SystemTimeToFileTime(&t,&created)&&SetFileTime(f,&created,nullptr,nullptr));CloseHandle(f);}
    Stores dest(base/L"dest-data");dest.names.Save({{names.begin()->first,L"移行先を保持"}});
    CacheExchangeOptions input{target,options.package,work,true,true,true};
    CacheExchangeProgress preview;ImportCachePackage(input,dest.disk,dest.mdb,&dest.names,preview,true);
    check(preview.entries==2&&preview.disk==2&&preview.mdb==2&&dest.disk.GetStatus().entries==0&&dest.mdb.Status().entries==0&&dest.names.Snapshot().size()==1,"preview validates source content without registering cache or names");
    CacheExchangeProgress imported;ImportCachePackage(input,dest.disk,dest.mdb,&dest.names,imported);
    check(imported.entries==2&&imported.disk==2&&imported.mdb==2&&imported.names==1,"different-root cache and metadata import succeeds");
    Pixels held;bool known=false;SourceDigest actual{};auto destA=target/L"A"/L"写真.PNG";
    check(dest.disk.Get(ThumbnailCache::Key(destA.wstring())+L"|256x256|v2",held,false,&known,&actual)&&known&&actual==sha&&held.data==pixels.data,"imported pixels and source SHA match on the destination key");
    auto cached=dest.mdb.Read(destA.wstring(),-1,true,true);
    check(cached.text==ReadMdbSource(destA.wstring()).text,"destination filesystem date replaces source date without metadata reparse");
    check(dest.reads==0&&cached.peopleReady&&cached.revision==MdbRevision(destA.wstring()),"imported MDB uses destination identity without reparsing");
    check(dest.names.Snapshot().at(names.begin()->first)==L"移行先を保持"&&dest.names.Snapshot().size()==2,"name merge preserves existing names");
    auto diskBytes=dest.disk.GetStatus().bytes;CacheExchangeProgress again;ImportCachePackage(input,dest.disk,dest.mdb,&dest.names,again);
    check(again.disk==0&&again.mdb==0&&again.kept>=4&&dest.disk.GetStatus().bytes==diskBytes&&dest.mdb.Status().entries==2,"repeated import preserves existing cache and metadata");
    bool overwrite=false;try{CacheExchangeProgress p;ExportCachePackage(options,source.disk,source.mdb,names,p);}catch(...){overwrite=true;}check(overwrite,"export refuses an existing destination");
    source.disk.Configure(source.path/L"disk",{false,128ull*1024*1024});source.mdb.Configure(source.path/L"mdb",{false,0,100},ReadMdbSource,{});source.disk.WaitIdle();source.mdb.WaitIdle();
    auto zip=options;zip.package=base/L"cache.zip";CacheExchangeProgress zipped;ExportCachePackage(zip,source.disk,source.mdb,names,zipped);
    check(zipped.entries==2&&fs::file_size(zip.package)>100,"disabled but retained disk/MDB can export ZIP");
    Stores zipDest(base/L"zip-dest");auto zipInput=input;zipInput.package=zip.package;CacheExchangeProgress zipResult;ImportCachePackage(zipInput,zipDest.disk,zipDest.mdb,&zipDest.names,zipResult);
    check(zipResult.disk==2&&zipResult.mdb==2,"built-in ZIP roundtrip");
    auto invalid=[&](const wchar_t* name,const char* sql){auto path=base/name;fs::copy_file(options.package,path);Sql(path,sql);Stores empty(base/(std::wstring(name)+L"-dest"));auto bad=input;bad.package=path;bool rejected=false;try{CacheExchangeProgress p;ImportCachePackage(bad,empty.disk,empty.mdb,&empty.names,p);}catch(...){rejected=true;}check(rejected&&empty.disk.GetStatus().entries==0&&empty.mdb.Status().entries==0,"invalid package is rejected before registering entries");};
    invalid(L"bad-path.kpecache","UPDATE paths SET relative='..\\escape.png' WHERE rowid=(SELECT MIN(rowid) FROM paths)");
    invalid(L"bad-metadata.kpecache","UPDATE assets SET body='corrupt'");
    invalid(L"bad-pixels.kpecache","UPDATE assets SET pixel_hash=zeroblob(32)");
    invalid(L"bad-dimensions.kpecache","UPDATE assets SET width=12,height=16");
    invalid(L"bad-names.kpecache","UPDATE names SET name='changed'");
    invalid(L"bad-mapping.kpecache","UPDATE paths SET relative='other.png' WHERE rowid=(SELECT MIN(rowid) FROM paths)");
    invalid(L"bad-version.kpecache","PRAGMA user_version=2");
    auto corrupt=base/L"bad.zip";fs::copy_file(zip.package,corrupt);{std::fstream file(corrupt,std::ios::binary|std::ios::in|std::ios::out);file.seekg(140);char byte=0;file.get(byte);file.seekp(140);file.put(byte^1);}
    bool badZip=false;try{auto bad=input;bad.package=corrupt;CacheExchangeProgress p;ImportCachePackage(bad,dest.disk,dest.mdb,&dest.names,p);}catch(...){badZip=true;}check(badZip&&dest.disk.GetStatus().entries==2,"corrupt ZIP is rejected without replacing existing cache");
    {
        Stores full(base/L"full-mdb");full.mdb.Read(a.wstring());full.mdb.WaitIdle();Sql(full.path/L"mdb"/L"mdb.sqlite","UPDATE photos SET bytes=25000000");
        auto limited=input;limited.disk=false;limited.names=false;CacheExchangeProgress result;ImportCachePackage(limited,full.disk,full.mdb,&full.names,result);
        check(result.mdb==0&&result.skipped==2&&full.mdb.Status().entries==1,"full MDB import preserves existing records without eviction");
    }
    {
        auto folder=base/L"ab-budget";fs::create_directories(folder/L"Data");fs::create_directories(folder/L"autobackup");auto backup=folder/L"autobackup"/L"AB_keep.png";Sparse(backup,126ull*1024*1024);
        DiskThumbnailCache disk;DiskThumbnailCache::Config config{true,128ull*1024*1024};config.backupLedger=folder/L"Data"/L"backups.json";disk.Configure(folder/L"disk",config);disk.WaitIdle();
        auto limited=input;limited.mdb=false;limited.names=false;CacheExchangeProgress result;ImportCachePackage(limited,disk,dest.mdb,nullptr,result);
        check(result.disk==0&&result.skipped==2&&disk.GetStatus().entries==0&&fs::file_size(backup)==126ull*1024*1024,"full shared AB budget skips import without deleting backups");
    }
    {
        Stores disabled(base/L"disabled");disabled.disk.Configure(disabled.path/L"disk",{false,128ull*1024*1024});disabled.mdb.Configure(disabled.path/L"mdb",{false,0,100},ReadMdbSource,{});disabled.disk.WaitIdle();disabled.mdb.WaitIdle();
        auto off=input;off.names=false;CacheExchangeProgress result;ImportCachePackage(off,disabled.disk,disabled.mdb,nullptr,result);
        check(result.disk==0&&result.mdb==0&&result.skipped==4&&disabled.disk.GetStatus().entries==0&&disabled.mdb.Status().entries==0,"import never enables disabled destinations");
    }
    {
        auto flat=base/L"flat";fs::create_directories(flat/L"changed-layout");fs::copy_file(a,flat/L"changed-layout"/L"写真.PNG");Stores moved(base/L"moved");
        auto search=input;search.photos=flat;search.findByName=true;search.names=false;CacheExchangeProgress result;ImportCachePackage(search,moved.disk,moved.mdb,nullptr,result);
        check(result.entries==1&&result.disk==1&&result.mdb==1&&result.missing==0,"optional same-name SHA search handles changed directory layouts and deduplicates targets");
    }
    auto destB=target/L"B"/L"写真.PNG";auto stamp=fs::last_write_time(destB);{std::fstream file(destB,std::ios::binary|std::ios::in|std::ios::out);file.seekp(20);file.put(111);}fs::last_write_time(destB,stamp);
    Stores mismatch(base/L"mismatch");CacheExchangeProgress changed;ImportCachePackage(input,mismatch.disk,mismatch.mdb,&mismatch.names,changed);
    check(changed.mismatch==1&&changed.disk==1&&changed.mdb==1,"same-name size and time changed-content photo is skipped");
    fs::remove(destB);Stores missing(base/L"missing");CacheExchangeProgress absent;ImportCachePackage(input,missing.disk,missing.mdb,&missing.names,absent);check(absent.missing==1&&absent.disk==1,"missing source does not prevent other photos from importing");
    CacheExchangeProgress cancelled;cancelled.cancel=true;auto cancelledOutput=options;cancelledOutput.package=base/L"cancelled.zip";bool stopped=false;try{ExportCachePackage(cancelledOutput,source.disk,source.mdb,names,cancelled);}catch(...){stopped=true;}check(stopped&&!fs::exists(cancelledOutput.package),"cancelled export publishes no package");
    dest.mdb.Stop();Sql(dest.path/L"mdb"/L"mdb.sqlite","PRAGMA foreign_keys=ON; DELETE FROM photos");check(Count(dest.path/L"mdb"/L"mdb.sqlite","SELECT COUNT(*) FROM photo_content")==0,"legacy-style deletion cascades to SHA bindings");
    check(Hash(a)==sha&&Hash(b)==sha,"all cache transfers keep original source bytes");
}
void CaptureV0412Ui(const fs::path&,HWND);
int CacheExchangeUiTest(){
    auto root=AppDirectory();std::ofstream report(root/L"cache-exchange-ui-result.txt");
    auto check=[&](bool ok,const char* text){if(!ok)throw std::runtime_error(text);report<<"PASS: "<<text<<std::endl;};
    try{
        int savedPoint=app.fontPt;
        for(int point:{savedPoint,24})for(bool dark:{false,true}){app.fontPt=point;app.darkTheme=dark;ApplyTheme();ShowCacheExchange(app.window,[&](HWND h){
            check(GetDlgItem(h,4005)&&GetDlgItem(h,4006)&&GetDlgItem(h,4007),"cache components individually selectable");
            RECT size{0,0,480+GetSystemMetrics(SM_CXVSCROLL),320};AdjustWindowRectEx(&size,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,0);SetWindowPos(h,nullptr,0,0,size.right-size.left,size.bottom-size.top,SWP_NOMOVE|SWP_NOZORDER);SendMessageW(h,WM_VSCROLL,SB_BOTTOM,0);
            RECT client{},button{};GetClientRect(h,&client);GetWindowRect(GetDlgItem(h,4101),&button);MapWindowPoints(nullptr,h,reinterpret_cast<POINT*>(&button),2);check(button.bottom<=client.bottom&&button.top>=0,"minimum dialog retains footer controls");
            RECT output{};GetWindowRect(GetDlgItem(h,4013),&output);MapWindowPoints(nullptr,h,reinterpret_cast<POINT*>(&output),2);check((GetWindowLongPtrW(GetDlgItem(h,4013),GWL_STYLE)&WS_VISIBLE)&&output.top>=0&&output.bottom<=button.top,"minimum dialog keeps results visible at both font sizes");
            auto name=std::wstring(L"cache-exchange-")+(dark?L"dark-":L"light-")+std::to_wstring(point)+L"pt.png";CaptureV0412Ui(root/name,h);SendMessageW(h,WM_CLOSE,0,0);
        });}
        app.fontPt=savedPoint;ApplyUiFont(app.window);
        auto base=root/(L"cache-exchange-ui-"+std::to_wstring(GetTickCount64()));auto photos=base/L"source",target=base/L"target";fs::create_directories(photos);fs::create_directories(target);auto original=photos/L"写真.PNG";auto pixels=Fixture(original);fs::copy_file(original,target/L"写真.PNG");auto sha=Hash(original);
        app.diskCache=true;ConfigureDiskCache();app.disk.WaitIdle();app.disk.Clear();app.disk.WaitIdle();check(app.disk.Put(ThumbnailCache::Key(original.wstring())+L"|256x256|v2",original.wstring(),pixels,true,&sha),"UI source cache prepared");
        app.mdbEnabled=true;ConfigureMdb();app.mdb.WaitIdle();app.mdb.Read(original.wstring());
        auto package=base/L"ui.zip";
        ShowCacheExchange(app.window,[&](HWND h){
            auto wait=[&](auto done){auto until=GetTickCount64()+20000;while(!done()){if(GetTickCount64()>until)throw std::runtime_error("exchange UI timeout");MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}Sleep(5);}};
            SetDlgItemTextW(h,4001,photos.c_str());SetDlgItemTextW(h,4003,package.c_str());CheckDlgButton(h,4006,BST_CHECKED);SendMessageW(h,WM_COMMAND,4101,0);
            check(!IsWindowEnabled(GetDlgItem(h,4101)),"export runs asynchronously and disables repeated start");wait([&]{return IsWindowEnabled(GetDlgItem(h,4101));});report<<"UI export: "<<winrt::to_string(Text(GetDlgItem(h,4013)))<<std::endl;check(fs::exists(package)&&Text(GetDlgItem(h,4013)).find(L"書き出し完了")==0,"UI worker exports a cache ZIP");
            SetDlgItemTextW(h,4001,target.c_str());auto count=app.disk.GetStatus().entries;SendMessageW(h,WM_COMMAND,4014,0);wait([&]{return IsWindowEnabled(GetDlgItem(h,4101));});check(app.disk.GetStatus().entries==count&&Text(GetDlgItem(h,4013)).find(L"確認結果")==0,"UI preview registers nothing");
            SendMessageW(h,WM_COMMAND,4102,0);wait([&]{return IsWindowEnabled(GetDlgItem(h,4101));});Pixels held;check(app.disk.Get(ThumbnailCache::Key((target/L"写真.PNG").wstring())+L"|256x256|v2",held,false)&&held.data==pixels.data&&Text(GetDlgItem(h,4013)).find(L"取り込み完了")==0,"UI import binds the cache to destination photos");
            auto cancel=base/L"cancel.zip";SetDlgItemTextW(h,4003,cancel.c_str());SendMessageW(h,WM_COMMAND,4101,0);SendMessageW(h,WM_COMMAND,IDCANCEL,0);wait([&]{return IsWindowEnabled(GetDlgItem(h,4101));});check(!fs::exists(cancel)&&Text(GetDlgItem(h,4013)).find(L"中止")==0,"UI cancellation publishes no output");SendMessageW(h,WM_CLOSE,0,0);
        });
        auto cancel=base/L"close.zip";ShowCacheExchange(app.window,[&](HWND h){SetDlgItemTextW(h,4001,photos.c_str());SetDlgItemTextW(h,4003,cancel.c_str());SendMessageW(h,WM_COMMAND,4101,0);check(!CloseCacheExchange(),"application close defers while export is active");});
        check(!fs::exists(cancel),"application close cancels and joins the exchange worker");
        report<<"ALL PASSED"<<std::endl;return 0;
    }catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;return 1;}
}
