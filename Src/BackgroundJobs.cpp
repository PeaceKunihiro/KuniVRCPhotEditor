#include "ImageDecode.h"
#include "Performance.h"
#include "ViewerRuntime.h"
#include "PhotosLauncher.h"
bool CurrentJob(const Job& job) {
    if(job.cancelled&&job.cancelled->load())return false;
    if(job.kind==-1)return job.applyGeneration==app.backgroundGeneration;
    if (job.kind == 3 || job.kind == 4) return true; // A click requests this exact file even if selection changes.
    return (!job.diskPrefetch||(job.diskGeneration==app.diskGeneration&&(job.manualCache||app.disk.PriorityFolder(fs::path(job.path).parent_path().wstring())))) && job.generation == app.currentGeneration &&
        (job.kind != 1 || job.thumbnailGeneration == app.currentThumbnailGeneration) &&
        ((job.kind != 2 && job.kind != 5) || job.selection == app.currentSelection);
}
void Worker(bool thumbnails,unsigned workerIndex) {
    WorkerLifetime lifetime;
    auto init = RoInitialize(RO_INIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> factory;
    auto factoryHr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    while (!app.stopping) {
        Job job;
        { std::unique_lock<std::mutex> lock(app.mutex);
          auto next = [&] { auto i=std::find_if(app.jobs.begin(),app.jobs.end(),[&](const Job& j){return j.kind<6&&(j.kind==1)==thumbnails&&!j.diskPrefetch;});
              return i!=app.jobs.end()?i:std::find_if(app.jobs.begin(),app.jobs.end(),[&](const Job& j){return j.kind<6&&(j.kind==1)==thumbnails;}); };
          app.wake.wait(lock, [&] { return app.stopping || ((!thumbnails||workerIndex<perf::Snapshot().limit)&&next()!=app.jobs.end()); });
          if (app.stopping) break; auto i = next(); job = std::move(*i); app.jobs.erase(i); }
        if (!CurrentJob(job)) continue;
        perf::Context context(job.kind==1?(job.diskPrefetch?perf::Priority::Prefetch:perf::Priority(job.imagePriority)):perf::Priority::Foreground,[&]{if(app.stopping||!CurrentJob(job))throw image::Error(image::Failure::Cancelled,"表示要求は更新されました。");});
        Result result; result.job = job;
        try {
            struct Busy {bool thumbnail;Busy(bool active):thumbnail(active){if(thumbnail){auto n=++app.thumbnailActive;auto peak=app.thumbnailPeak.load();while(peak<n&&!app.thumbnailPeak.compare_exchange_weak(peak,n)){}}}~Busy(){if(thumbnail)--app.thumbnailActive;}} busy(thumbnails);
            if(job.kind==1&&!job.diskPrefetch)for(unsigned elapsed=0;elapsed<app.thumbnailDelayMs&&CurrentJob(job)&&!app.stopping;elapsed+=5)Sleep(5);
            if(!CurrentJob(job))continue;
            if(job.kind==1||job.kind==2||job.kind==5){result.job.sourceKey=ThumbnailCache::Key(job.path);if(!job.sourceKey.empty()&&job.sourceKey!=result.job.sourceKey)throw std::runtime_error("Source changed; reload before viewing");}
            if(job.kind==-1){LoadBackdropJob(result);}
            else if (job.kind == 4) {
                BatchProgress(job,L"保存中：コピー検証・バックアップ・原本置換…");
                if(job.overwrite)result.text=SaveMetadataOverwrite(job.path,job.fingerprint,job.edit,job.autoBackup,job.backupLimit,job.preserve);
                else SaveMetadataCopy(job.path, job.destination, job.fingerprint, job.edit);
                result.summary = ReadPhotoSummary(job.destination);
            } else if (job.kind == 5) {
                // Original-resolution preview only; metadata/edit state is left untouched.
                image::Request r;r.path=job.path;r.width=r.height=job.width==1024?1024:UINT_MAX;r.factory=factory.Get();r.check=[&]{if(app.stopping||!CurrentJob(job))throw image::Error(image::Failure::Cancelled,"表示要求は更新されました。");};result.pixels=image::Load(r).pixels;
                if(result.job.sourceKey!=ThumbnailCache::Key(job.path))throw std::runtime_error("Source changed; reload before viewing");
            } else if (job.kind == 3) {
                auto launch=LaunchImageViewer(job.path,job.destination,job.preserve==L"exe-only");
                result.text=launch.chooseExecutable?L"choose-exe":launch.stage;
                if(FAILED(launch.status))result.error=launch.detail;
            } else if (job.kind == 0) {
                if (!fs::is_directory(job.path)) throw std::runtime_error("not directory");
                for (auto& entry : fs::directory_iterator(job.path)) {
                    if (app.stopping || job.generation != app.currentGeneration) break;
                    std::error_code error;
                    if(entry.is_directory(error)){result.directories.push_back(entry.path().wstring());continue;}
                    if (!entry.is_regular_file(error)) continue;
                    if (BrowserImageExtension(entry.path())) result.files.push_back(entry.path().wstring());
                }
                SortFiles(result.directories,0,[&]{return !app.stopping&&CurrentJob(job);});
                SortFiles(result.files,job.sortMode,[&]{return !app.stopping&&CurrentJob(job);});
            } else {
                if (job.kind == 2) {
                    for(unsigned elapsed=0;elapsed<app.metadataDelayMs && CurrentJob(job)&&!app.stopping;elapsed+=10)Sleep(10);
                    if(!CurrentJob(job)||app.stopping)continue;
                    try { result.editable=InspectEditable(job.path,&result.summary); }
                    catch (const std::exception& e) { result.editError=winrt::to_hstring(e.what()).c_str(); result.summary=ReadPhotoSummary(job.path); }
                }
                std::wstring cacheKey;
                auto cacheTicket = app.cache.Ticket();
                auto diskTicket=app.disk.Ticket();
                const bool diskInitializing=job.kind==1&&app.disk.Indexing();
                bool cached=false,diskHit=false,known=false,hasDigest=false;
                SourceDigest sourceDigest{};
                std::unique_ptr<ThumbnailSource> source;
                if(job.kind==1){
                    image::Info cachedInfo;cachedInfo.width=cachedInfo.height=256;image::Request cachedRequest;auto cachedAdmission=perf::Acquire(&cachedInfo,cachedRequest);
                    cacheKey=ThumbnailCache::Key(job.path);
                    bool reuse=app.reuseThumbnailNames.load();
                    cached=app.cache.Get(cacheKey,result.pixels,&known,&sourceDigest);
                    if(cached&&reuse&&!known){app.cache.Erase(cacheKey);cached=false;}
                    if(!cached)cached=diskHit=app.disk.Get(cacheKey+L"|256x256|v2",result.pixels,true,&known,&sourceDigest);
                    if(reuse&&cached&&!known){cached=false;diskHit=false;}
                    hasDigest=cached&&known;
                    if(reuse&&!cached){
                        try{
                        source=std::make_unique<ThumbnailSource>(job.path);
                        if(source->key!=cacheKey)throw std::runtime_error("Source changed while opening thumbnail");
                        sourceDigest=source->Digest([&]{return !app.stopping&&CurrentJob(job);});hasDigest=true;
                        cached=app.cache.GetSource(source->name,source->size,sourceDigest,result.pixels);
                        if(cached){Pixels diskPixels;diskHit=app.disk.GetSource(source->name,source->size,sourceDigest,diskPixels);}
                        else cached=diskHit=app.disk.GetSource(source->name,source->size,sourceDigest,result.pixels);
                        }catch(...){source.reset();hasDigest=false;cached=false;diskHit=false;}
                    }
                    if(cached&&cachedAdmission->ram){result.pixels.ram=cachedAdmission->ram;mylist::ShrinkReservation(cachedAdmission->ram,result.pixels.data.size(),false);}
                }
                if(app.stopping||!CurrentJob(job))continue;
                if(!cached){
                    image::Request r;r.path=job.path;r.width=r.height=job.kind==1?256:job.previewImage?1024:1;r.informationOnly=job.kind==2&&!job.previewImage;r.factory=factory.Get();r.check=[&]{if(app.stopping||!CurrentJob(job))throw image::Error(image::Failure::Cancelled,"表示要求は更新されました。");};
                    if(job.kind==2)r.wicMetadata=[&](IWICBitmapDecoder* decoder,IWICBitmapFrameDecode* frame){UINT width=0,height=0;winrt::check_hresult(frame->GetSize(&width,&height));result.summary.values[2]=std::to_wstring(width)+L" × "+std::to_wstring(height)+L" px";result.text=Info(decoder,frame,job.path)+L"\r\n"+result.summary.notes+result.summary.xmpDetail;};
                    auto decoded=image::Load(r);result.pixels=std::move(decoded.pixels);
                    if(job.kind==2&&decoded.source.format==image::Format::WebP){auto& source=decoded.source;result.summary.values[2]=std::to_wstring(source.width)+L" × "+std::to_wstring(source.height)+L" px";result.text=L"ファイル名: "+fs::path(job.path).filename().wstring()+L"\r\nフルパス: "+job.path+L"\r\n形式: WebP\r\n画像: "+result.summary.values[2];if(source.animated)result.text+=L"\r\nアニメーション: 合成済み先頭フレームの静止表示";if(source.exif)result.text+=L"\r\nEXIFあり（タグ展開・回転補正は未対応）";if(source.icc)result.text+=L"\r\nICCあり（色プロファイル適用は未対応）";result.text+=L"\r\n"+result.summary.notes+result.summary.xmpDetail;}
                }
                if (job.kind == 1 && CurrentJob(job) && cacheKey == ThumbnailCache::Key(job.path)) {if(job.manualCache){
                    result.cacheMemory=app.cache.PutAvailable(cacheKey,result.pixels,cacheTicket);
                    if(job.manualDisk)result.cacheDisk=diskHit||app.disk.Put(cacheKey+L"|256x256|v2",job.path,result.pixels,true,hasDigest?&sourceDigest:nullptr,diskTicket);
                    if(job.manualMdb&&CurrentJob(job))result.cacheMdb=app.mdb.AddAvailable(job.path);
                }else{if(!job.diskPrefetch)app.cache.Put(cacheKey,result.pixels,cacheTicket);if(!diskHit&&!diskInitializing)app.disk.Put(cacheKey+L"|256x256|v2",job.path,result.pixels,false,hasDigest?&sourceDigest:nullptr,diskTicket);}
                    if(hasDigest)app.cache.SetSource(cacheKey,ThumbnailSourceName(job.path),fs::file_size(job.path),sourceDigest,cacheTicket);
                }
            }
        } catch (const winrt::hresult_error& error) { result.error = ErrorText(error.code()); }
          catch (const fs::filesystem_error& error) { result.error = ErrorText(HRESULT_FROM_WIN32(error.code().value())); }
          catch (const std::exception& error) { result.error = winrt::to_hstring(error.what()).c_str(); }
          catch (...) { result.error = L"読込みエラー: パスまたはファイルを確認してください。"; }
        if(result.error.empty()){if(job.kind==2&&!job.manualCache&&!result.summary.metadataFailed)app.mdb.QueueAutomatic(job.path);if(job.kind==4){app.mdb.Invalidate(job.destination);app.mdb.Queue(job.destination);}}
        if (app.stopping || !CurrentJob(job)) continue;
        { std::unique_lock<std::mutex> lock(app.mutex);
          app.wake.wait(lock, [] { return app.stopping || app.results.size() < 32; });
          if (app.stopping) break;
          bool notify = app.results.empty(); app.results.push_back(std::move(result));
          if (notify) PostMessageW(app.window, WM_RESULTS, 0, 0); }
    }
    factory.Reset(); if (SUCCEEDED(init)) RoUninitialize();
}

Job ThumbnailJob(int index) {
    ++app.thumbnailJobsIssued;
    Job job{ 1, app.generation, 0, index, app.files[index], L"", app.thumbnailGeneration, app.activeThumbnailWidth };
    job.cancelled=std::make_shared<std::atomic<bool>>(false);app.thumbnailRequests[index]=job.cancelled;app.thumbnailSignals.push_back({index,job.cancelled});RECT item{},client{};GetClientRect(app.list,&client);ListView_GetItemRect(app.list,index,&item,LVIR_BOUNDS);job.imagePriority=index==app.selected?0:item.bottom>=0&&item.top<=client.bottom?1:2;
    try{job.sourceKey=ThumbnailCache::Key(job.path);}catch(...){}
    return job;
}
