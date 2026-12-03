#include "ViewerRuntime.h"
bool CurrentJob(const Job& job) {
    if(job.kind==-1)return job.applyGeneration==app.backgroundGeneration;
    if (job.kind == 3 || job.kind == 4) return true; // A click requests this exact file even if selection changes.
    return (!job.diskPrefetch||(job.diskGeneration==app.diskGeneration&&(job.manualCache||app.disk.PriorityFolder(fs::path(job.path).parent_path().wstring())))) && job.generation == app.currentGeneration &&
        (job.kind != 1 || job.thumbnailGeneration == app.currentThumbnailGeneration) &&
        ((job.kind != 2 && job.kind != 5) || job.selection == app.currentSelection);
}
void Worker(bool thumbnails) {
    WorkerLifetime lifetime;
    auto init = RoInitialize(RO_INIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> factory;
    auto factoryHr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    while (!app.stopping) {
        Job job;
        { std::unique_lock<std::mutex> lock(app.mutex);
          auto next = [&] { auto i=std::find_if(app.jobs.begin(),app.jobs.end(),[&](const Job& j){return j.kind<6&&(j.kind==1)==thumbnails&&!j.diskPrefetch;});
              return i!=app.jobs.end()?i:std::find_if(app.jobs.begin(),app.jobs.end(),[&](const Job& j){return j.kind<6&&(j.kind==1)==thumbnails;}); };
          app.wake.wait(lock, [&] { return app.stopping || next() != app.jobs.end(); });
          if (app.stopping) break; auto i = next(); job = std::move(*i); app.jobs.erase(i); }
        if (!CurrentJob(job)) continue;
        Result result; result.job = job;
        try {
            struct Busy {bool thumbnail;Busy(bool active):thumbnail(active){if(thumbnail){auto n=++app.thumbnailActive;auto peak=app.thumbnailPeak.load();while(peak<n&&!app.thumbnailPeak.compare_exchange_weak(peak,n)){}}}~Busy(){if(thumbnail)--app.thumbnailActive;}} busy(thumbnails);
            if(job.kind==1||job.kind==2||job.kind==5){result.job.sourceKey=ThumbnailCache::Key(job.path);if(!job.sourceKey.empty()&&job.sourceKey!=result.job.sourceKey)throw std::runtime_error("Source changed; reload before viewing");}
            if(job.kind==-1){LoadBackdropJob(result);}
            else if (job.kind == 4) {
                BatchProgress(job,L"保存中：コピー検証・バックアップ・原本置換…");
                if(job.overwrite)result.text=SaveMetadataOverwrite(job.path,job.fingerprint,job.edit,job.autoBackup,job.backupLimit,job.preserve);
                else SaveMetadataCopy(job.path, job.destination, job.fingerprint, job.edit);
                result.summary = ReadPhotoSummary(job.destination);
            } else if (job.kind == 5) {
                // Original-resolution preview only; metadata/edit state is left untouched.
                if(Same(fs::path(job.path).extension().wstring(),L".webp")) {
                    auto image=ReadWebP(job.path,job.width==1024?1024:UINT_MAX,job.width==1024?1024:UINT_MAX);
                    result.pixels={image.width,image.height,std::move(image.pixels)};
                } else {
                    winrt::check_hresult(factoryHr);
                    ComPtr<IWICBitmapDecoder> decoder;
                    winrt::check_hresult(factory->CreateDecoderFromFilename(job.path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder));
                    ComPtr<IWICBitmapFrameDecode> frame;winrt::check_hresult(decoder->GetFrame(0,&frame));
                    result.pixels=Decode(factory.Get(),frame.Get(),job.width==1024?1024:UINT_MAX,job.width==1024?1024:UINT_MAX);
                }
                if(result.job.sourceKey!=ThumbnailCache::Key(job.path))throw std::runtime_error("Source changed; reload before viewing");
            } else if (job.kind == 3) {
                std::wstring detail;
                auto hr = ActivatePhotos(job.path, detail);
                if (FAILED(hr)) result.error = detail + ErrorText(hr);
            } else if (job.kind == 0) {
                if (!fs::is_directory(job.path)) throw std::runtime_error("not directory");
                for (auto& entry : fs::directory_iterator(job.path)) {
                    if (app.stopping || job.generation != app.currentGeneration) break;
                    std::error_code error;
                    if(entry.is_directory(error)){result.directories.push_back(entry.path().wstring());continue;}
                    if (!entry.is_regular_file(error)) continue;
                    auto extension = entry.path().extension().wstring();
                    if (Same(extension, L".png") || Same(extension, L".jpg") || Same(extension, L".jpeg") || Same(extension, L".webp")) result.files.push_back(entry.path().wstring());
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
                bool cached=false,diskHit=false,known=false,hasDigest=false;
                SourceDigest sourceDigest{};
                std::unique_ptr<ThumbnailSource> source;
                if(job.kind==1){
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
                }
                if(app.stopping||!CurrentJob(job))continue;
                if (!cached && Same(fs::path(job.path).extension().wstring(), L".webp")) {
                    auto image = ReadWebP(job.path, job.kind==1?256:job.previewImage?1024:1, job.kind==1?256:job.previewImage?1024:1);
                    result.pixels = { image.width, image.height, std::move(image.pixels) };
                    if (job.kind == 2) {
                        result.summary.values[2] = std::to_wstring(image.sourceWidth) + L" × " + std::to_wstring(image.sourceHeight) + L" px";
                        result.text = L"ファイル名: " + fs::path(job.path).filename().wstring() + L"\r\nフルパス: " + job.path + L"\r\n形式: WebP\r\n画像: " + result.summary.values[2];
                        if (image.animated) result.text += L"\r\nアニメーション: 合成済み先頭フレームの静止表示";
                        if (image.exif) result.text += L"\r\nEXIFあり（タグ展開・回転補正は未対応）";
                        if (image.icc) result.text += L"\r\nICCあり（色プロファイル適用は未対応）";
                        result.text += L"\r\n" + result.summary.notes + result.summary.xmpDetail;
                    }
                } else if (!cached) {
                winrt::check_hresult(factoryHr);
                ComPtr<IWICBitmapDecoder> decoder;
                winrt::check_hresult(factory->CreateDecoderFromFilename(job.path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder));
                ComPtr<IWICBitmapFrameDecode> frame; winrt::check_hresult(decoder->GetFrame(0, &frame));
                if (job.kind == 1) result.pixels = Decode(factory.Get(), frame.Get(), 256, 256);
                if (job.kind == 2) {
                    if(job.previewImage)result.pixels=Decode(factory.Get(),frame.Get(),1024,1024);
                    UINT width = 0, height = 0; winrt::check_hresult(frame->GetSize(&width, &height));
                    result.summary.values[2] = std::to_wstring(width) + L" × " + std::to_wstring(height) + L" px";
                    result.text = Info(decoder.Get(), frame.Get(), job.path) + L"\r\n" + result.summary.notes + result.summary.xmpDetail;
                }
                }
                if (job.kind == 1 && CurrentJob(job) && cacheKey == ThumbnailCache::Key(job.path)) {if(job.manualCache){
                    result.cacheMemory=app.cache.PutAvailable(cacheKey,result.pixels,cacheTicket);
                    if(job.manualDisk)result.cacheDisk=diskHit||app.disk.Put(cacheKey+L"|256x256|v2",job.path,result.pixels,true,hasDigest?&sourceDigest:nullptr,diskTicket);
                    if(job.manualMdb&&CurrentJob(job))result.cacheMdb=app.mdb.AddAvailable(job.path);
                }else{if(!job.diskPrefetch)app.cache.Put(cacheKey,result.pixels,cacheTicket);if(!diskHit)app.disk.Put(cacheKey+L"|256x256|v2",job.path,result.pixels,false,hasDigest?&sourceDigest:nullptr,diskTicket);}
                    if(hasDigest)app.cache.SetSource(cacheKey,ThumbnailSourceName(job.path),fs::file_size(job.path),sourceDigest,cacheTicket);
                }
            }
        } catch (const winrt::hresult_error& error) { result.error = ErrorText(error.code()); }
          catch (const fs::filesystem_error& error) { result.error = ErrorText(HRESULT_FROM_WIN32(error.code().value())); }
          catch (const std::exception& error) { result.error = winrt::to_hstring(error.what()).c_str(); }
          catch (...) { result.error = L"読込みエラー: パスまたはファイルを確認してください。"; }
        if(result.error.empty()){if((job.kind==1||job.kind==2)&&!job.manualCache)app.mdb.Queue(job.path);if(job.kind==4){app.mdb.Invalidate(job.destination);app.mdb.Queue(job.destination);}}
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
    Job job{ 1, app.generation, 0, index, app.files[index], L"", app.thumbnailGeneration, app.activeThumbnailWidth };
    try{job.sourceKey=ThumbnailCache::Key(job.path);}catch(...){}
    return job;
}
