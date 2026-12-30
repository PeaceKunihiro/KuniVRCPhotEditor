#include "MyListPlayer.h"
#include "Performance.h"
#include <random>

#pragma comment(lib,"d2d1.lib")
void DrawPreviewBitmap(HDC,const RECT&,const Pixels&,const BYTE*);

namespace mylist {
namespace {
std::unique_ptr<Player> folderPlayer;
}

Player::~Player() { StopDecoder(); }

void Player::CancelDecoding() {
    std::lock_guard<std::mutex> lock(decodeMutex);
    jobs.clear();
    if (decoding) decoding->Cancel();
    results.clear();
}

void Player::StopDecoder() {
    {
        std::lock_guard<std::mutex> lock(decodeMutex);
        stopping = true;
        jobs.clear();
        if (decoding) decoding->Cancel();
    }
    wake.notify_all();
    if (decoder.joinable()) decoder.join();
    results.clear();
}

void CreateInlineCanvas(Player& player, int id) {
    player.canvas = CreateWindowExW(0, L"KuniMyListCanvas", L"",
        WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP, 0, 0, 1, 1, player.h,
        reinterpret_cast<HMENU>(INT_PTR(id)), GetModuleHandleW(nullptr), &player);
}

int PlaybackVram(const Player& s){return s.store?s.store->Configuration().vramMiB:s.folderVramMiB;}
HWND VisibleCanvas(Player& s){return s.separate&&IsWindowVisible(s.separate)?s.separate:s.canvas;}
void Request(Player& s,const Item& item,bool next){if(!next&&(!s.current||s.current->item.id!=item.id))s.warned=false;RECT r{};GetClientRect(VisibleCanvas(s),&r);DecodeJob job{item,s.epoch,UINT(std::max(1L,r.right)),UINT(std::max(1L,r.bottom)),next};std::lock_guard<std::mutex> l(s.decodeMutex);if(!next){s.jobs.clear();if(s.decoding)s.decoding->Cancel();while(!s.results.empty())s.results.pop_front();}s.jobs.push_back(job);s.wake.notify_one();}
void Decoder(Player& s){s.decoder=std::thread([&]{auto hr=RoInitialize(RO_INIT_MULTITHREADED);for(;;){DecodeJob job;auto progress=std::make_shared<Progress>();{std::unique_lock<std::mutex> l(s.decodeMutex);s.wake.wait(l,[&]{return s.stopping||!s.jobs.empty();});if(s.stopping)break;job=s.jobs.front();s.jobs.pop_front();s.decoding=progress;}
 perf::Context context(job.next?perf::Priority::Prefetch:perf::Priority::Foreground,[&]{progress->Check();});IoThread io(*progress);auto frame=std::make_shared<Frame>();frame->item=job.item;try{frame->source=s.store?s.store->Resolve(job.item,*progress):Resolved{job.item.path};auto w=job.width,h=job.height;uint64_t gpuBytes=uint64_t(PlaybackVram(s))*MiB/3;while(uint64_t(w)*h*4>gpuBytes&&(w>1||h>1)){w=std::max(1u,w/2);h=std::max(1u,h/2);}auto info=image::Inspect(frame->source.path,[&]{progress->Check();});frame->required=image::Estimate(info,w,h).total;frame->ram=ReserveDecode(frame->source.path,w,h,*progress,!job.next);auto budget=frame->ram->bytes;
 frame->pixels=DecodeImage(frame->source.path,w,h,budget,*progress);for(size_t at=3;at<frame->pixels.data.size();at+=4)frame->pixels.data[at]=255;ShrinkReservation(frame->ram,frame->pixels.data.size());if(!frame->source.cached)frame->source.hold.reset();}catch(const image::Error& e){frame->pixels={};frame->ram.reset();frame->failure=e.kind;if(e.required)frame->required=e.required;frame->error=winrt::to_hstring(e.what()).c_str();}catch(const std::exception& e){frame->pixels={};frame->ram.reset();frame->error=winrt::to_hstring(e.what()).c_str();}catch(...){frame->pixels={};frame->ram.reset();frame->error=L"画像を表示できません。";}
 {std::lock_guard<std::mutex> l(s.decodeMutex);if(!progress->cancel)s.results.push_back({job,frame});s.decoding.reset();}}
 if(SUCCEEDED(hr))RoUninitialize();});}
void ResetTarget(Player& s){s.bitmap.Reset();s.oldBitmap.Reset();s.nextBitmap.Reset();s.target.Reset();}
void Paint(HWND h,Player& s){PAINTSTRUCT ps{};BeginPaint(h,&ps);RECT r{};GetClientRect(h,&r);if(r.right<=0||r.bottom<=0){EndPaint(h,&ps);return;}
 try{if(!s.factory)winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,s.factory.GetAddressOf()));if(!s.target){auto props=D2D1::RenderTargetProperties();props.dpiX=props.dpiY=96;auto hwnd=D2D1::HwndRenderTargetProperties(h,D2D1::SizeU(r.right,r.bottom));auto hr=s.factory->CreateHwndRenderTarget(props,hwnd,&s.target);if(FAILED(hr)){props.type=D2D1_RENDER_TARGET_TYPE_SOFTWARE;winrt::check_hresult(s.factory->CreateHwndRenderTarget(props,hwnd,&s.target));}}
 auto upload=[&](const std::shared_ptr<Frame>& frame,ComPtr<ID2D1Bitmap>& bitmap){if(!bitmap&&frame&&!frame->pixels.data.empty()){auto& p=frame->pixels;auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);winrt::check_hresult(s.target->CreateBitmap(D2D1::SizeU(p.width,p.height),p.data.data(),p.width*4,props,&bitmap));}};
 auto vram=uint64_t(PlaybackVram(s))*MiB;uint64_t needed=(s.current?s.current->pixels.data.size():0)+(s.previous?s.previous->pixels.data.size():0);if(needed>vram){s.previous.reset();s.oldBitmap.Reset();}upload(s.current,s.bitmap);upload(s.previous,s.oldBitmap);upload(s.next,s.nextBitmap);
 s.target->BeginDraw();auto background=h==s.canvas?ThemeBackground():RGB(0,0,0);s.target->Clear(D2D1::ColorF(GetRValue(background)/255.f,GetGValue(background)/255.f,GetBValue(background)/255.f));double t=s.previous?std::clamp(double(GetTickCount64()-s.changed)/s.playback.milliseconds,0.0,1.0):1.0;
 auto draw=[&](ID2D1Bitmap* b,float opacity,float shift){if(!b)return;auto size=b->GetSize();double scale=std::min(double(r.right)/size.width,double(r.bottom)/size.height);float w=float(size.width*scale),height=float(size.height*scale),x=(r.right-w)/2+shift,y=(r.bottom-height)/2;s.target->DrawBitmap(b,D2D1::RectF(x,y,x+w,y+height),opacity,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);};
 if(s.playback.effect==2&&s.oldBitmap){draw(s.oldBitmap.Get(),1,float(-t*r.right));draw(s.bitmap.Get(),1,float((1-t)*r.right));}else{draw(s.oldBitmap.Get(),1,0);draw(s.bitmap.Get(),float(t),0);}auto hr=s.target->EndDraw();if(hr==D2DERR_RECREATE_TARGET)ResetTarget(s);else winrt::check_hresult(hr);
 }catch(...){ResetTarget(s);FillRect(ps.hdc,&r,h==s.canvas?ThemeBrush():static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));if(s.current&&!s.current->pixels.data.empty()){auto& p=s.current->pixels;BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=p.width;info.bmiHeader.biHeight=-LONG(p.height);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;double scale=std::min(double(r.right)/p.width,double(r.bottom)/p.height);int w=int(p.width*scale),height=int(p.height*scale);SetStretchBltMode(ps.hdc,HALFTONE);StretchDIBits(ps.hdc,(r.right-w)/2,(r.bottom-height)/2,w,height,0,0,p.width,p.height,p.data.data(),&info,DIB_RGB_COLORS,SRCCOPY);}}
 auto message=s.current?(s.current->error.empty()?s.current->source.message:s.current->error):L"画像を選択してください。";if(!message.empty()){RECT label{10,8,r.right-10,std::min(100L,r.bottom)};SetBkMode(ps.hdc,TRANSPARENT);SetTextColor(ps.hdc,h==s.canvas?ThemeForeground():RGB(255,255,255));auto old=SelectObject(ps.hdc,UiFont());DrawTextW(ps.hdc,message.c_str(),int(message.size()),&label,DT_WORDBREAK|DT_NOPREFIX);SelectObject(ps.hdc,old);}EndPaint(h,&ps);
}
void SetFrame(Player& s,std::shared_ptr<Frame> frame){bool same=s.current&&s.current->item.id==frame->item.id;auto prefetched=frame==s.next?s.nextBitmap:ComPtr<ID2D1Bitmap>{};s.previous=s.current;s.oldBitmap=s.bitmap;s.bitmap=prefetched;s.nextBitmap.Reset();s.current=std::move(frame);s.changed=GetTickCount64();if(!same)s.displayed=s.changed;if(same||s.playback.effect==0||!s.current->error.empty()){s.previous.reset();s.oldBitmap.Reset();}InvalidateRect(VisibleCanvas(s),nullptr,FALSE);}
void UpdatePlayback(Player& s){
    std::deque<std::pair<DecodeJob,std::shared_ptr<Frame>>> results;
    {std::lock_guard<std::mutex> lock(s.decodeMutex);results.swap(s.results);}
    for(auto& [job,frame]:results){
        if(job.epoch!=s.epoch||(s.store&&!s.store->Current(job.item.id,job.item.generation)))continue;
        if(job.next){
            if(frame->error.empty()){
                s.next=frame;s.nextBitmap.Reset();
                if(s.target){
                    auto& p=frame->pixels;
                    auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
                    s.target->CreateBitmap(D2D1::SizeU(p.width,p.height),p.data.data(),p.width*4,props,&s.nextBitmap);
                }
            }
            continue;
        }
        SetFrame(s,frame);
        if(!frame->error.empty()){
            if(s.reportError)s.reportError(frame->error);
            if(!s.warned&&frame->failure==image::Failure::Budget){
                s.warned=true;
                if(!s.suppressMemoryWarning&&EnsureMemory(VisibleCanvas(s),frame->required)){++s.epoch;s.previous.reset();s.next.reset();Request(s,frame->item);}
            }
        }else if(s.playing&&s.at+1<int(s.playlist.size()))Request(s,s.playlist[s.at+1],true);
    }
    const auto now=GetTickCount64();
    if(s.resizeDue&&now>=s.resizeDue){
        s.resizeDue=0;
        if(s.playing&&!s.playlist.empty())Request(s,s.playlist[s.at]);
        else if(s.current)Request(s,s.current->item);
    }
    if(s.previous){
        if(now-s.changed>=uint64_t(s.playback.milliseconds)){
            s.previous.reset();s.oldBitmap.Reset();InvalidateRect(VisibleCanvas(s),nullptr,FALSE);
        }else if(now-s.lastPaint>=uint64_t(1000/s.playback.fps)){
            s.lastPaint=now;InvalidateRect(VisibleCanvas(s),nullptr,FALSE);
        }
    }
    if(s.playing&&!s.paused&&!s.playback.presentation&&s.current&&!s.playlist.empty()&&
        s.current->item.id==s.playlist[s.at].id&&now>=s.displayed+uint64_t(s.playback.seconds)*1000){
        s.displayed=now;Advance(s,1);
    }
}
LRESULT CALLBACK CanvasProc(HWND h,UINT m,WPARAM w,LPARAM l){auto s=reinterpret_cast<Player*>(GetWindowLongPtrW(h,GWLP_USERDATA));if(m==WM_NCCREATE){s=static_cast<Player*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s));}if(!s)return DefWindowProcW(h,m,w,l);
 if((h==s->canvas&&m==WM_PAINT)||m==WM_PRINTCLIENT||m==WM_PRINT){PAINTSTRUCT paint{};auto dc=m==WM_PAINT?BeginPaint(h,&paint):reinterpret_cast<HDC>(w);RECT rect{};GetClientRect(h,&rect);FillRect(dc,&rect,h==s->canvas?ThemeBrush():static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));if(s->current&&!s->current->pixels.data.empty())DrawPreviewBitmap(dc,rect,s->current->pixels,s->current->pixels.data.data());else{SetBkMode(dc,TRANSPARENT);SetTextColor(dc,ThemeForeground());auto old=SelectObject(dc,UiFont());auto message=s->current?s->current->error:L"画像プレビュー";DrawTextW(dc,message.c_str(),-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);SelectObject(dc,old);}if(m==WM_PAINT)EndPaint(h,&paint);return 0;}

 if(m==WM_DPICHANGED){auto rect=reinterpret_cast<RECT*>(l);if(h==s->separate)SetWindowPos(h,nullptr,rect->left,rect->top,rect->right-rect->left,rect->bottom-rect->top,SWP_NOACTIVATE|SWP_NOZORDER);return 0;}if(m==WM_PAINT){Paint(h,*s);return 0;}if(m==WM_ERASEBKGND)return 1;if(m==WM_SIZE){if(h==VisibleCanvas(*s)){RECT r{};GetClientRect(h,&r);if(s->target&&FAILED(s->target->Resize(D2D1::SizeU(std::max(1L,r.right),std::max(1L,r.bottom)))))ResetTarget(*s);++s->epoch;s->next.reset();s->nextBitmap.Reset();s->CancelDecoding();s->resizeDue=GetTickCount64()+200;InvalidateRect(h,nullptr,FALSE);}return 0;}
 if(s->folderPlayback){
    if(m==WM_TIMER){UpdatePlayback(*s);return 0;}
    if(m==WM_CLOSE||(m==WM_KEYDOWN&&w==VK_ESCAPE)){PostMessageW(app.window,WM_APP+36,reinterpret_cast<WPARAM>(h),0);return 0;}
 }
 if(m==WM_LBUTTONUP){Advance(*s,1);return 0;}if(m==WM_RBUTTONUP){Advance(*s,-1);return 0;}if(m==WM_KEYDOWN){if(!s->playback.presentation&&(w==VK_RIGHT||w==VK_SPACE))Advance(*s,1);if(!s->playback.presentation&&w==VK_LEFT)Advance(*s,-1);if(w==VK_ESCAPE&&s->separate){if(s->fullscreen)TogglePlayerFullscreen(*s);else if(s->embedded)SendMessageW(s->separate,WM_CLOSE,0,0);else ToggleSeparate(*s);}return 0;}
 if(m==WM_CLOSE&&h==s->separate){if(s->embedded){s->playing=false;ShowWindow(h,SW_HIDE);ShowWindow(s->canvas,SW_SHOW);ResetTarget(*s);++s->epoch;if(s->requestSelection)s->requestSelection();}else ToggleSeparate(*s);return 0;}return DefWindowProcW(h,m,w,l);
}
void RegisterCanvasClass(){
    WNDCLASSW wc{};wc.lpfnWndProc=CanvasProc;wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"KuniMyListCanvas";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    RegisterClassW(&wc);
}
Playback LoadFolderPlayback(){
    bool legacy=false;auto bytes=ReadSettingsSection(AppDirectory(),L"folderSlideshow",L"",legacy);
    Playback value;
    if(bytes.empty())return value;
    auto config=JsonObject::Parse(winrt::to_hstring(bytes));
    auto number=[&](const wchar_t* key,int fallback,int low,int high){
        auto n=config.GetNamedNumber(key,fallback);
        Need(n>=low&&n<=high&&std::floor(n)==n,"スライドショウ設定の範囲が不正です。");
        return int(n);
    };
    value.seconds=number(L"seconds",value.seconds,1,3600);
    value.effect=number(L"effect",value.effect,0,2);
    value.milliseconds=number(L"milliseconds",value.milliseconds,100,10000);
    value.fps=number(L"fps",value.fps,5,60);
    Need(value.fps%5==0,"FPSは5刻みです。");
    value.random=config.GetNamedBoolean(L"random",false);
    value.repeat=config.GetNamedBoolean(L"repeat",false);
    value.presentation=config.GetNamedBoolean(L"presentation",false);
    return value;
}
void BeginPlayback(Player& player, std::vector<Item> items) {
    player.playlist = std::move(items);
    Need(!player.playlist.empty(), "画像が登録されていません。");
    if (player.playback.random)
        std::shuffle(player.playlist.begin(), player.playlist.end(), std::mt19937(std::random_device{}()));
    player.at = 0;
    player.playing = true;
    player.paused = false;
    ++player.epoch;
    player.next.reset();
    Request(player, player.playlist.front());
}

void Advance(Player& s,int delta){if(s.playlist.empty())return;int to=s.at+delta;if(to<0)return;if(to>=int(s.playlist.size())){if(!s.playback.repeat){s.playing=false;return;}to=0;if(s.playback.random&&s.playlist.size()>1){auto last=s.playlist.back().id;std::shuffle(s.playlist.begin(),s.playlist.end(),std::mt19937(std::random_device{}()));if(s.playlist.front().id==last)std::swap(s.playlist[0],s.playlist[1]);}}s.at=to;if(s.next&&s.next->item.id==s.playlist[to].id){SetFrame(s,s.next);s.next.reset();if(to+1<int(s.playlist.size()))Request(s,s.playlist[to+1],true);}else{++s.epoch;s.next.reset();Request(s,s.playlist[to]);}}
void ToggleSeparate(Player& s){if(s.embedded&&s.separate){ShowWindow(s.separate,SW_SHOW);ShowWindow(s.canvas,SW_HIDE);ResetTarget(s);SetForegroundWindow(s.separate);++s.epoch;if(s.requestSelection)s.requestSelection();return;}ResetTarget(s);if(s.separate){auto h=s.separate;s.separate=nullptr;s.fullscreen=false;DestroyWindow(h);ShowWindow(s.canvas,SW_SHOW);}else{auto context=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);s.separate=CreateWindowExW(0,L"KuniMyListCanvas",L"マイリスト・スライドショウ",WS_OVERLAPPEDWINDOW,100,100,960,640,s.embedded?app.window:s.h,nullptr,GetModuleHandleW(nullptr),&s);if(context)SetThreadDpiAwarenessContext(context);ShowWindow(s.canvas,SW_HIDE);ShowWindow(s.separate,SW_SHOW);SetFocus(s.separate);}++s.epoch;s.next.reset();s.resizeDue=0;if(s.requestSelection)s.requestSelection();InvalidateRect(VisibleCanvas(s),nullptr,FALSE);}
void TogglePlayerFullscreen(Player& s){if(!s.separate)ToggleSeparate(s);if(!s.fullscreen){GetWindowRect(s.separate,&s.restoreRect);MONITORINFO m{sizeof(m)};GetMonitorInfoW(MonitorFromWindow(s.separate,MONITOR_DEFAULTTONEAREST),&m);SetWindowLongPtrW(s.separate,GWL_STYLE,WS_POPUP|WS_VISIBLE);SetWindowPos(s.separate,HWND_TOP,m.rcMonitor.left,m.rcMonitor.top,m.rcMonitor.right-m.rcMonitor.left,m.rcMonitor.bottom-m.rcMonitor.top,SWP_FRAMECHANGED);}else{SetWindowLongPtrW(s.separate,GWL_STYLE,WS_OVERLAPPEDWINDOW|WS_VISIBLE);SetWindowPos(s.separate,nullptr,s.restoreRect.left,s.restoreRect.top,s.restoreRect.right-s.restoreRect.left,s.restoreRect.bottom-s.restoreRect.top,SWP_FRAMECHANGED|SWP_NOZORDER);}s.fullscreen=!s.fullscreen;}
void CloseFolderSlideshow(WPARAM expected){
    if(expected&&(!folderPlayer||expected!=reinterpret_cast<WPARAM>(folderPlayer->separate)))return;
    auto player=std::move(folderPlayer);
    if(player&&player->separate)DestroyWindow(player->separate);
}
void StartFolderSlideshow(HWND owner,const std::vector<std::wstring>& files){
    Need(!files.empty(),"表示できる画像がありません。");
    auto player=std::make_unique<Player>();
    player->folderPlayback=true;player->playback=LoadFolderPlayback();
    player->folderVramMiB=LoadConfig(AppDirectory()).vramMiB;
    for(const auto& file:files){Item item;item.id=Id(player->playlist.size()+1);item.path=file;player->playlist.push_back(std::move(item));}
    if(player->playback.random)std::shuffle(player->playlist.begin(),player->playlist.end(),std::mt19937(std::random_device{}()));
    RegisterCanvasClass();CloseFolderSlideshow();
    player->separate=CreateWindowExW(0,L"KuniMyListCanvas",L"スライドショウ",
        WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,960,640,
        owner,nullptr,GetModuleHandleW(nullptr),player.get());
    winrt::check_bool(player->separate!=nullptr);
    player->h=player->separate;
    folderPlayer=std::move(player);
    try{
        auto& state=*folderPlayer;
        ShowWindow(state.h,SW_SHOW);state.resizeDue=0;Decoder(state);state.playing=true;Request(state,state.playlist.front());
        winrt::check_bool(SetTimer(state.h,1,16,nullptr)!=0);
    }catch(...){CloseFolderSlideshow();throw;}
}
bool FolderSlideshowShowing(const std::wstring& path){
    if(!folderPlayer||!folderPlayer->current)return false;
    auto& frame=*folderPlayer->current;
    if(!frame.error.empty())throw std::runtime_error(winrt::to_string(frame.error));
    return frame.item.path==path&&!frame.pixels.data.empty();
}
}
