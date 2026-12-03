#include "ViewerRuntime.h"
#include <numeric>
namespace {
HBITMAP ReferenceThumbnail(const Pixels& pixels, int width) {
    const bool transparent=HasBackdrop();
    const int height = ThumbnailHeight(width);
    BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr; HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) return nullptr;
    auto target = static_cast<BYTE*>(bits);auto bg=ThemeBackground();int background[]{GetBValue(bg),GetGValue(bg),GetRValue(bg)};
    for(int i=0;i<width*height;++i)for(int c=0;c<3;++c)target[i*4+c]=transparent?0:BYTE(background[c]);
    for (int i = 0; i < width * height; ++i) target[i * 4 + 3] = transparent?0:255;
    if (!pixels.width || !pixels.height) return bitmap;
    bool tile=app.hideFileNames;
    double scale=tile?std::max(double(width)/pixels.width,double(height)/pixels.height):std::min({1.0,double(width)/pixels.width,double(height)/pixels.height});
    UINT drawWidth=tile?UINT(width):std::max(1U,UINT(pixels.width*scale)),drawHeight=tile?UINT(height):std::max(1U,UINT(pixels.height*scale));
    double spanX=tile?width/scale:pixels.width,spanY=tile?height/scale:pixels.height;
    double sourceLeft=(pixels.width-spanX)/2,sourceTop=(pixels.height-spanY)/2;
    auto x = (width - drawWidth) / 2, y = (height - drawHeight) / 2;
    for (UINT row = 0; row < drawHeight; ++row) for (UINT col = 0; col < drawWidth; ++col) {
        double sx=std::clamp(sourceLeft+(col+0.5)*spanX/drawWidth-0.5,0.0,double(pixels.width-1)),sy=std::clamp(sourceTop+(row+0.5)*spanY/drawHeight-0.5,0.0,double(pixels.height-1));
        UINT x0 = UINT(sx), y0 = UINT(sy), x1 = std::min(x0 + 1, pixels.width - 1), y1 = std::min(y0 + 1, pixels.height - 1);
        double fx = sx - x0, fy = sy - y0; double channels[4]{};
        for (int c = 0; c < 4; ++c) channels[c] =
            (1 - fy) * ((1 - fx) * pixels.data[(size_t(y0) * pixels.width + x0) * 4 + c] + fx * pixels.data[(size_t(y0) * pixels.width + x1) * 4 + c]) +
            fy * ((1 - fx) * pixels.data[(size_t(y1) * pixels.width + x0) * 4 + c] + fx * pixels.data[(size_t(y1) * pixels.width + x1) * 4 + c]);
        auto dest = target + ((row + y) * width + col + x) * 4;
        for (int c = 0; c < 3; ++c) dest[c] = BYTE(std::clamp(transparent?(channels[3]>0?channels[c]*255/channels[3]:0):channels[c]+background[c]*(255-channels[3])/255, 0.0, 255.0));
        if(transparent)dest[3]=BYTE(std::clamp(channels[3],0.0,255.0));
    }
    return bitmap;
}


std::vector<BYTE> BitmapBytes(HBITMAP bitmap){
    DIBSECTION section{};if(!bitmap||!GetObjectW(bitmap,sizeof(section),&section))throw std::runtime_error("bitmap");
    auto data=static_cast<BYTE*>(section.dsBm.bmBits);return {data,data+size_t(section.dsBm.bmWidthBytes)*section.dsBm.bmHeight};
}
template<class F> double Measure(F action){
    std::vector<double> times;action();
    for(int i=0;i<11;++i){auto start=std::chrono::steady_clock::now();action();times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());}
    std::sort(times.begin(),times.end());return times[5];
}
}
void RunThumbnailPerformanceTests(const fs::path& root,std::ostream& report){
    auto check=[&](bool ok,const char* message){if(!ok)throw std::runtime_error(message);report<<"PASS: "<<message<<std::endl;};
    auto base=root/(L"thumbnail-v0100-"+std::to_wstring(GetTickCount64()));
    fs::create_directories(base/L"a");fs::create_directories(base/L"b");fs::create_directories(base/L"c");
    auto a=base/L"a"/L"photo.png",b=base/L"b"/L"photo.png",c=base/L"c"/L"photo.png";
    {std::ofstream file(a,std::ios::binary);std::vector<char> bytes(1024*1024,'a');file.write(bytes.data(),bytes.size());}
    fs::copy_file(a,b);fs::copy_file(a,c);
    {std::fstream file(c,std::ios::binary|std::ios::in|std::ios::out);file.put('b');}
    fs::last_write_time(b,fs::last_write_time(a));fs::last_write_time(c,fs::last_write_time(a));
    auto digest=[&](const fs::path& path){ThumbnailSource source(path.wstring());return source.Digest();};
    auto sha=digest(a),other=digest(c);
    check(sha==digest(b)&&sha!=other,"whole-source SHA distinguishes same-name/size/time changed content");
    {ThumbnailSource source(a.wstring());auto writer=CreateFileW(a.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);check(writer==INVALID_HANDLE_VALUE,"source snapshot denies concurrent writes");if(writer!=INVALID_HANDLE_VALUE)CloseHandle(writer);}
    bool cancelled=false;try{ThumbnailSource source(a.wstring());source.Digest([]{return false;});}catch(...){cancelled=true;}check(cancelled,"source hashing can be cancelled");
    auto key=[](const fs::path& path){return ThumbnailCache::Key(path.wstring())+L"|256x256|v2";};
    Pixels pixels{256,191,std::vector<BYTE>(256*191*4)},out;
    for(size_t i=0;i<pixels.data.size();++i)pixels.data[i]=BYTE(i*37);
    DiskThumbnailCache::Config config{true,128ull*1024*1024};
    auto folder=base/L"disk";
    {DiskThumbnailCache disk;disk.Configure(folder,config);disk.WaitIdle();
        check(disk.Put(key(a),a.wstring(),pixels,true,&sha),"store source-bound cache");
        bool known=false;SourceDigest actual{};
        check(disk.Get(key(a),out,true,&known,&actual)&&known&&actual==sha&&out.data==pixels.data,"source-bound payload verifies and reads");
        check(disk.GetSource(L"photo.png",fs::file_size(b),digest(b),out)&&out.data==pixels.data,"same name in another directory reuses pixels");
        check(!disk.GetSource(L"photo.png",fs::file_size(c),other,out)&&!disk.GetSource(L"other.png",fs::file_size(b),sha,out),"different contents and different names never reuse");
        check(disk.GetStatus().entries==1,"cross-directory lookup adds no duplicate disk payload");
        std::atomic<bool> correct{true};std::vector<std::thread> workers;
        for(int n=0;n<4;++n)workers.emplace_back([&]{for(int i=0;i<60;++i){Pixels held;if(!disk.Get(key(a),held)||held.data!=pixels.data)correct=false;}});
        for(auto& worker:workers)worker.join();disk.WaitIdle();check(correct,"four-worker parallel reads retain exact pixels");
        report<<"median_ms disk_get="<<Measure([&]{if(!disk.Get(key(a),out,false))throw std::runtime_error("disk benchmark");})<<std::endl;
        disk.WaitIdle();
    }
    {DiskThumbnailCache disk;disk.Configure(folder,config);disk.WaitIdle();
        check(disk.GetSource(L"photo.png",fs::file_size(b),sha,out),"source binding survives process-style cache reopen");
        check(disk.Put(key(c),c.wstring(),pixels,true),"legacy-format writer remains supported");
        bool known=true;check(disk.Get(key(c),out,false,&known)&&!known,"legacy-format cache reads without inventing a source binding");
        check(!disk.GetSource(L"photo.png",fs::file_size(c),other,out),"legacy entry cannot serve unverified cross-directory lookup");
        disk.WaitIdle();
        std::atomic<bool> run{true};std::thread reader([&]{while(run){Pixels held;disk.Get(key(a),held);}});
        auto staleTicket=disk.Ticket();disk.Clear();disk.WaitIdle();check(!disk.Put(key(a),a.wstring(),pixels,true,&sha,staleTicket),"clear rejects a pre-clear generation writer");run=false;reader.join();
        check(disk.GetStatus().entries==0&&!disk.Get(key(a),out)&&!disk.GetSource(L"photo.png",fs::file_size(b),sha,out),"clear removes source candidates while reads are active");
        check(disk.Put(key(a),a.wstring(),pixels,true,&sha),"cache can refill after clear");disk.WaitIdle();
    }
    for(auto& item:fs::directory_iterator(folder))if(item.path().extension()==L".dtc"){std::fstream file(item.path(),std::ios::binary|std::ios::in|std::ios::out);file.seekp(-1,std::ios::end);file.put(char(19));}
    {DiskThumbnailCache disk;disk.Configure(folder,config);disk.WaitIdle();check(!disk.Get(key(a),out)&&!disk.GetSource(L"photo.png",fs::file_size(b),sha,out),"corrupt bound pixels are rejected through both lookup paths");}
    ThumbnailCache memory;auto ticket=memory.Ticket();auto ramKey=ThumbnailCache::Key(a.wstring());memory.Put(ramKey,pixels,ticket);memory.SetSource(ramKey,L"photo.png",fs::file_size(a),sha,ticket);
    check(memory.GetSource(L"photo.png",fs::file_size(b),sha,out)&&out.data==pixels.data&&!memory.GetSource(L"photo.png",fs::file_size(c),other,out),"RAM-only content reuse works without disk or MDB");
    report<<"median_ms ram_get="<<Measure([&]{memory.Get(ramKey,out);})<<" source_sha_1MiB="<<Measure([&]{digest(a);})<<std::endl;
    memory.Clear();memory.Put(ramKey,pixels,ticket);check(!memory.Get(ramKey,out),"stale generation cannot repopulate RAM");
    auto settings=ParseViewerSettings("{\"version\":4}");check(!settings.reuseThumbnailNames,"old settings default cross-directory reuse OFF");
    settings.reuseThumbnailNames=true;check(ParseViewerSettings(SerializeViewerSettings(settings)).reuseThumbnailNames,"cross-directory option persists");
    for(bool tile:{false,true})for(bool dark:{false,true})for(int width:{64,128,256}){
        app.hideFileNames=tile;app.darkTheme=dark;
        HBITMAP before=ReferenceThumbnail(pixels,width),after=Thumbnail(pixels,width);
        bool same=BitmapBytes(before)==BitmapBytes(after);DeleteObject(before);DeleteObject(after);
        check(same,"precomputed sampling preserves rendered bitmap exactly");
    }
    app.hideFileNames=false;app.darkTheme=false;
    auto render=[&](bool optimized){HBITMAP image=optimized?Thumbnail(pixels,256):ReferenceThumbnail(pixels,256);if(!image)throw std::runtime_error("thumbnail benchmark");DeleteObject(image);};
    report<<"median_ms thumbnail_reference="<<Measure([&]{render(false);})<<" thumbnail_optimized="<<Measure([&]{render(true);})<<std::endl;
    // Exercise the actual WIC scaler/decoder with a valid synthetic PNG.
    auto png=base/L"decode.png";ComPtr<IWICImagingFactory> factory;winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
    ComPtr<IWICStream> stream;winrt::check_hresult(factory->CreateStream(&stream));winrt::check_hresult(stream->InitializeFromFilename(png.c_str(),GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> encoder;winrt::check_hresult(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));winrt::check_hresult(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;winrt::check_hresult(encoder->CreateNewFrame(&frame,nullptr));winrt::check_hresult(frame->Initialize(nullptr));winrt::check_hresult(frame->SetSize(1920,1080));WICPixelFormatGUID format=GUID_WICPixelFormat24bppBGR;winrt::check_hresult(frame->SetPixelFormat(&format));
    std::vector<BYTE> image(1920*1080*3);for(size_t i=0;i<image.size();++i)image[i]=BYTE(i*7+i/1920);
    winrt::check_hresult(frame->WritePixels(1080,1920*3,UINT(image.size()),image.data()));winrt::check_hresult(frame->Commit());winrt::check_hresult(encoder->Commit());frame.Reset();encoder.Reset();stream.Reset();
    report<<"median_ms png_decode_1920x1080_to_256="<<Measure([&]{ComPtr<IWICBitmapDecoder> decoder;winrt::check_hresult(factory->CreateDecoderFromFilename(png.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder));ComPtr<IWICBitmapFrameDecode> source;winrt::check_hresult(decoder->GetFrame(0,&source));auto decoded=Decode(factory.Get(),source.Get(),256,256);if(decoded.width!=256||decoded.height!=144)throw std::runtime_error("decode dimensions");})<<std::endl;
}

void CaptureV0412Ui(const fs::path&,HWND);
void RunThumbnailCacheUiTests(const fs::path& root,std::ostream& report){
    auto check=[&](bool ok,const char* text){if(!ok)throw std::runtime_error(text);report<<"PASS: v0100 "<<text<<std::endl;};
    auto pump=[&]{auto end=GetTickCount64()+15000;while(app.folderPending||!ThumbnailsReady()){if(GetTickCount64()>end)throw std::runtime_error("thumbnail reuse worker timeout");MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}Sleep(10);}};
    check(!app.reuseThumbnailNames,"reuse setting starts OFF in UI fixture");
    for(bool dark:{false,true}){
        app.darkTheme=dark;ApplyTheme();
        ShowCacheSettings(1,[&](HWND dialog){
            check(GetDlgItem(dialog,2450)&&IsDlgButtonChecked(dialog,2450)==BST_UNCHECKED,"common SHA reuse checkbox is present");
            CheckDlgButton(dialog,2450,BST_CHECKED);
            CaptureV0412Ui(root/(dark?L"thumbnail-reuse-dark.png":L"thumbnail-reuse-light.png"),dialog);
        });
        check(!app.reuseThumbnailNames,"cancel discards reuse change");
    }
    ShowCacheSettings(0,[&](HWND dialog){CheckDlgButton(dialog,2450,BST_CHECKED);SendMessageW(dialog,WM_COMMAND,IDOK,0);});
    check(app.reuseThumbnailNames,"apply enables reuse");
    auto base=root/(L"thumbnail-worker-"+std::to_wstring(GetTickCount64()));fs::create_directories(base/L"a");fs::create_directories(base/L"b");
    auto a=base/L"a"/L"photo.jpg",b=base/L"b"/L"photo.jpg";fs::copy_file(root/L"sample.jpg",a);fs::copy_file(a,b);
    SourceDigest sha{};{ThumbnailSource source(a.wstring());sha=source.Digest();}
    Pixels sentinel{1,1,{19,37,73,255}},held;
    app.cache.Clear();auto ticket=app.cache.Ticket();auto keyA=ThumbnailCache::Key(a.wstring()),keyB=ThumbnailCache::Key(b.wstring());
    app.cache.Put(keyA,sentinel,ticket);app.cache.SetSource(keyA,L"photo.jpg",fs::file_size(a),sha,ticket);
    OpenFolder(b.parent_path().wstring());pump();
    bool known=false;check(app.cache.Get(keyB,held,&known)&&known&&held.data==sentinel.data,"real worker reuses RAM content across directories and binds current path");
    OpenFolder(a.parent_path().wstring(),true);pump();known=false;
    check(app.cache.Get(keyA,held,&known)&&known&&held.width>1,"real decoder creates source-bound pixels while the source handle is protected");
    app.cache.Clear();app.diskCache=true;ConfigureDiskCache();app.disk.WaitIdle();app.disk.Clear();app.disk.WaitIdle();
    check(app.disk.Put(keyA+L"|256x256|v2",a.wstring(),sentinel,true,&sha),"disk integration seed created");
    OpenFolder(b.parent_path().wstring(),true);pump();
    known=false;check(app.cache.Get(keyB,held,&known)&&known&&held.data==sentinel.data&&app.disk.GetStatus().entries==1,"real worker reuses disk payload without adding alias file");
    fs::create_directories(base/L"c");auto c=base/L"c"/L"photo.jpg";fs::copy_file(a,c);
    for(int i=0;i<app.diskCacheVisits;++i)app.disk.Visit(c.parent_path().wstring());app.disk.WaitIdle();
    OpenFolder(c.parent_path().wstring());pump();known=false;
    check(app.cache.Get(ThumbnailCache::Key(c.wstring()),held,&known)&&known&&held.data==sentinel.data&&app.disk.GetStatus().entries==1,"RAM reuse also preserves an existing shared disk payload");
    ShowCacheSettings(0,[&](HWND dialog){CheckDlgButton(dialog,2450,BST_UNCHECKED);SendMessageW(dialog,WM_COMMAND,IDOK,0);});
    check(!app.reuseThumbnailNames,"apply disables reuse");
    app.diskCache=false;ConfigureDiskCache();app.disk.WaitIdle();app.darkTheme=false;ApplyTheme();SaveSettings();
}
