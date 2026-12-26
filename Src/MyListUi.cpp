#include "MyListInternal.h"
#include "AppVersion.h"
#include "ImageDecode.h"
#include "Performance.h"
#include "MyListGrid.h"
#include "ImageGridAppearance.h"
#include <windowsx.h>
#include <d2d1.h>
#include <future>
#include <random>
#include <iomanip>
#include <webp/decode.h>
#include <uxtheme.h>
#pragma comment(lib,"d2d1.lib")
void CaptureV0412Ui(const std::filesystem::path&,HWND);
void DrawPreviewBitmap(HDC,const RECT&,const Pixels&,const BYTE*);
namespace mylist {
namespace {
HWND manager=nullptr,registrationWindow=nullptr;bool closeApplication=false;
Id viewedList=0;std::wstring viewedName;
struct DirectoryView {bool valid=false;std::wstring folder,query,focused,top;int topY=0;std::vector<std::wstring> all,files,selected,directories;} directoryView;
void RememberDirectory(){
 if(app.mylistView)return;
 directoryView={};directoryView.valid=true;directoryView.folder=app.folder;directoryView.query=app.appliedQuery;directoryView.all=app.allFiles;directoryView.files=app.files;directoryView.directories=app.directories;directoryView.selected=SelectedFiles();
 if(app.selected>=0&&app.selected<int(app.files.size()))directoryView.focused=app.files[app.selected];
 RECT client{};GetClientRect(app.list,&client);int top=INT_MAX;
 for(int i=ListView_GetNextItem(app.list,-1,LVNI_VISIBLEONLY);i>=0&&i<int(app.files.size());i=ListView_GetNextItem(app.list,i,LVNI_VISIBLEONLY)){RECT r{};if(ListView_GetItemRect(app.list,i,&r,LVIR_BOUNDS)&&r.bottom>0&&r.top<top){top=r.top;directoryView.top=app.files[i];directoryView.topY=r.top;}}
}
std::weak_ptr<Store> activeStore;
enum{Lists=5101,Name,Actions,ImageActions,PlayActions,ZipActions,Entries,Info,Stop,Canvas,Settings,Address,ManagementInfo};
enum{NewList=5201,RenameList,DeleteList,AddSelected,AddFiles,RemoveEntry,MoveUp,MoveDown,CacheImages,RestoreImages,SpecifyImage,BulkSpecify,DeleteCache,ExportList,ImportList,Play,Next,Previous,Pause,Detach,FullScreen,PlaySettings,Repair,RecoverOperations};
std::wstring Pick(HWND h,bool folder,bool save,const wchar_t* title,const wchar_t* filter=L"*.*"){
 ComPtr<IFileDialog> dialog;if(save){ComPtr<IFileSaveDialog> d;winrt::check_hresult(CoCreateInstance(CLSID_FileSaveDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&d)));dialog=d;}else{ComPtr<IFileOpenDialog> d;winrt::check_hresult(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&d)));dialog=d;}
 DWORD flags=0;dialog->GetOptions(&flags);dialog->SetOptions(flags|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|(folder?FOS_PICKFOLDERS:0));dialog->SetTitle(title);COMDLG_FILTERSPEC type{folder?L"フォルダー":L"対象ファイル",filter};if(!folder)dialog->SetFileTypes(1,&type);auto result=dialog->Show(h);if(result==HRESULT_FROM_WIN32(ERROR_CANCELLED))return {};winrt::check_hresult(result);ComPtr<IShellItem> item;winrt::check_hresult(dialog->GetResult(&item));PWSTR path=nullptr;winrt::check_hresult(item->GetDisplayName(SIGDN_FILESYSPATH,&path));std::wstring out=path;CoTaskMemFree(path);return out;
}
std::vector<std::wstring> PickImages(HWND h){ComPtr<IFileOpenDialog> d;winrt::check_hresult(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&d)));d->SetOptions(FOS_FORCEFILESYSTEM|FOS_FILEMUSTEXIST|FOS_ALLOWMULTISELECT);COMDLG_FILTERSPEC filter{L"画像",L"*.png;*.jpg;*.jpeg;*.webp"};d->SetFileTypes(1,&filter);auto hr=d->Show(h);if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return {};winrt::check_hresult(hr);ComPtr<IShellItemArray> items;winrt::check_hresult(d->GetResults(&items));DWORD n=0;items->GetCount(&n);Need(n<=1000,"一度に1,000枚まで選択してください。");std::vector<std::wstring> files;for(DWORD i=0;i<n;++i){ComPtr<IShellItem> item;items->GetItemAt(i,&item);PWSTR path=nullptr;winrt::check_hresult(item->GetDisplayName(SIGDN_FILESYSPATH,&path));files.emplace_back(path);CoTaskMemFree(path);}return files;}
HWND Control(HWND h,const wchar_t* cls,const wchar_t* text,DWORD style,int id){auto child=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,0,0,100,24,h,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);return child;}
struct Form {
 std::wstring title;std::vector<std::pair<std::wstring,std::wstring>> fields;std::vector<std::pair<std::wstring,bool>> checks;bool result=false;int scroll=0;
};
void FormLayout(HWND h,Form& f){RECT r{};GetClientRect(h,&r);int row=UiControlHeight()+8,view=std::max(1,int(r.bottom)-row-16);std::vector<int> labels,checks;auto measure=[&](const std::wstring& text,int width){RECT bounds{0,0,std::max(1,width),0};HDC dc=GetDC(h);auto old=SelectObject(dc,UiFont());DrawTextW(dc,text.c_str(),int(text.size()),&bounds,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);SelectObject(dc,old);ReleaseDC(h,dc);return std::max(UiLineHeight()+6,int(bounds.bottom)+6);};int total=12;for(auto& field:f.fields){int height=measure(field.first,r.right-24);labels.push_back(height);total+=height+row;}for(auto& check:f.checks){int height=std::max(row,measure(check.first,r.right-56));checks.push_back(height);total+=height;}f.scroll=std::clamp(f.scroll,0,std::max(0,total-view));SCROLLINFO si{sizeof(si),SIF_RANGE|SIF_PAGE|SIF_POS};si.nMax=total-1;si.nPage=view;si.nPos=f.scroll;SetScrollInfo(h,SB_VERT,&si,TRUE);auto place=[&](int id,int y,int height){auto c=GetDlgItem(h,id);int top=y-f.scroll;MoveWindow(c,12,top,r.right-24,height,TRUE);ShowWindow(c,top>=0&&top+height<=view?SW_SHOW:SW_HIDE);};int y=10;for(size_t i=0;i<f.fields.size();++i){place(6000+int(i)*2,y,labels[i]);y+=labels[i];place(6001+int(i)*2,y,row-6);y+=row;}for(size_t i=0;i<f.checks.size();++i){place(6200+int(i),y,checks[i]-4);y+=checks[i];}MoveWindow(GetDlgItem(h,IDOK),r.right-224,r.bottom-row,100,row-6,TRUE);MoveWindow(GetDlgItem(h,IDCANCEL),r.right-114,r.bottom-row,104,row-6,TRUE);}
INT_PTR CALLBACK FormProc(HWND h,UINT m,WPARAM w,LPARAM l){auto f=reinterpret_cast<Form*>(GetWindowLongPtrW(h,DWLP_USER));if(m==WM_INITDIALOG){f=reinterpret_cast<Form*>(l);SetWindowLongPtrW(h,DWLP_USER,l);SetWindowTextW(h,f->title.c_str());for(size_t i=0;i<f->fields.size();++i){Control(h,L"STATIC",f->fields[i].first.c_str(),0,6000+int(i)*2);Control(h,L"EDIT",f->fields[i].second.c_str(),WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL,6001+int(i)*2);SendDlgItemMessageW(h,6001+int(i)*2,EM_SETLIMITTEXT,32700,0);}for(size_t i=0;i<f->checks.size();++i){Control(h,L"BUTTON",f->checks[i].first.c_str(),BS_AUTOCHECKBOX|BS_MULTILINE|WS_TABSTOP,6200+int(i));CheckDlgButton(h,6200+int(i),f->checks[i].second?BST_CHECKED:BST_UNCHECKED);}if(f->title==L"ZIPパスワード")SendDlgItemMessageW(h,6001,EM_SETPASSWORDCHAR,L'●',0);Control(h,L"BUTTON",L"確定",BS_DEFPUSHBUTTON|WS_TABSTOP,IDOK);Control(h,L"BUTTON",L"キャンセル",WS_TABSTOP,IDCANCEL);SetWindowPos(h,nullptr,0,0,640,520,SWP_NOMOVE|SWP_NOZORDER);ApplyDialogTheme(h);FormLayout(h,*f);return TRUE;}
 if(!f)return FALSE;if(m==WM_GETMINMAXINFO){reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={500,360};return TRUE;}if(m==WM_SIZE){FormLayout(h,*f);return TRUE;}if(m==WM_VSCROLL||m==WM_MOUSEWHEEL){SCROLLINFO si{sizeof(si),SIF_ALL};GetScrollInfo(h,SB_VERT,&si);if(m==WM_MOUSEWHEEL)f->scroll-=GET_WHEEL_DELTA_WPARAM(w)/WHEEL_DELTA*(UiControlHeight()+8)*2;else switch(LOWORD(w)){case SB_THUMBTRACK:f->scroll=si.nTrackPos;break;case SB_LINEUP:f->scroll-=UiControlHeight()+8;break;case SB_LINEDOWN:f->scroll+=UiControlHeight()+8;break;case SB_PAGEUP:f->scroll-=si.nPage;break;case SB_PAGEDOWN:f->scroll+=si.nPage;break;case SB_BOTTOM:f->scroll=si.nMax;break;case SB_TOP:f->scroll=0;break;}FormLayout(h,*f);return TRUE;}
 if(m==WM_COMMAND&&LOWORD(w)==IDOK){for(size_t i=0;i<f->fields.size();++i)f->fields[i].second=Text(GetDlgItem(h,6001+int(i)*2));for(size_t i=0;i<f->checks.size();++i)f->checks[i].second=IsDlgButtonChecked(h,6200+int(i))==BST_CHECKED;f->result=true;EndDialog(h,IDOK);return TRUE;}if(m==WM_CLOSE||(m==WM_COMMAND&&LOWORD(w)==IDCANCEL)){EndDialog(h,IDCANCEL);return TRUE;}
 if(m==WM_DRAWITEM&&ThemeDrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(l)))return TRUE;if(m==WM_CTLCOLORSTATIC||m==WM_CTLCOLOREDIT||m==WM_CTLCOLORBTN)return ThemeControlColor(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));if(m==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);FillRect(reinterpret_cast<HDC>(w),&r,ThemeBrush());return TRUE;}return FALSE;
}
bool EditForm(HWND h,Form& f){struct Template{DLGTEMPLATE d;WORD menu,cls,title;}t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_VSCROLL|WS_CLIPCHILDREN|DS_MODALFRAME|DS_CENTER,0,0,0,0,400,300},0,0,0};DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.d,h,FormProc,reinterpret_cast<LPARAM>(&f));return f.result;}
int ParseInt(const std::wstring& s,int lo,int hi){size_t at=0;auto value=std::stoll(s,&at);Need(at==s.size()&&value>=lo&&value<=hi,"設定値が範囲外です。");return int(value);}
Playback EditPlayback(HWND h,Playback old,bool folder=false,bool* accepted=nullptr){Form f{L"スライドショウ設定",{{L"順序 0:リスト順 1:逆順 2:登録昇順 3:登録降順 4:日付昇順 5:日付降順",std::to_wstring(old.order)},{L"表示時間（1～3600秒）",std::to_wstring(old.seconds)},{L"切替 0:即時 1:クロスフェード 2:スライド",std::to_wstring(old.effect)},{L"演出時間（100～10000ms）",std::to_wstring(old.milliseconds)},{L"演出FPS（5～60、5刻み）",std::to_wstring(old.fps)}},{{L"ランダム再生（1巡するまで重複しない）",old.random},{L"リピート",old.repeat},{L"発表モード（自動遷移しない）",old.presentation}}};if(folder)f.fields.erase(f.fields.begin());if(!EditForm(h,f))return old;Playback p;size_t field=0;if(!folder)p.order=ParseInt(f.fields[field++].second,0,5);p.seconds=ParseInt(f.fields[field++].second,1,3600);p.effect=ParseInt(f.fields[field++].second,0,2);p.milliseconds=ParseInt(f.fields[field++].second,100,10000);p.fps=ParseInt(f.fields[field].second,5,60);Need(p.fps%5==0,"FPSは5刻みです。");p.random=f.checks[0].second;p.repeat=f.checks[1].second;p.presentation=f.checks[2].second;if(accepted)*accepted=true;return p;}
struct Frame {image::Failure failure=image::Failure::Codec;uint64_t required=0;Item item;Resolved source;Pixels pixels;std::shared_ptr<Reservation> ram;std::wstring error;};
struct DecodeJob {Item item;uint64_t epoch=0;UINT width=1,height=1;bool next=false;};
struct UiState {
 HWND h=nullptr,canvas=nullptr,separate=nullptr;std::shared_ptr<Store> store;std::vector<List> lists;std::vector<Item> items,playlist;std::vector<std::wstring> selected;
 bool restoreListVisible=false,restoreSideVisible=false;std::unique_ptr<Grid> grid;int dragging=-1;bool refreshing=false;uint64_t detailsDue=0;
 bool folderPlayback=false,editing=true;int initialAction=0;int folderVramMiB=150;
 Id list=0;Playback playback;int at=0;bool playing=false,paused=false,busy=false,closing=false,fullscreen=false,warned=false,createSelected=false,embedded=false;uint64_t epoch=0,changed=0,displayed=0,lastPaint=0,lastProgress=0,resizeDue=0;RECT restoreRect{};
 std::future<std::wstring> operation;Progress progress;
 std::mutex decodeMutex;std::condition_variable wake;std::deque<DecodeJob> jobs;std::deque<std::pair<DecodeJob,std::shared_ptr<Frame>>> results;bool stopping=false;std::thread decoder;std::shared_ptr<Progress> decoding;
 std::shared_ptr<Frame> current,previous,next;ComPtr<ID2D1Factory> factory;ComPtr<ID2D1HwndRenderTarget> target;ComPtr<ID2D1Bitmap> bitmap,oldBitmap,nextBitmap;std::function<void(HWND)> inspect;std::exception_ptr inspectionError;
 ~UiState(){StopDecoder();}
 void StopDecoder(){{std::lock_guard<std::mutex> l(decodeMutex);stopping=true;jobs.clear();if(decoding)decoding->Cancel();}wake.notify_all();if(decoder.joinable())decoder.join();}
};
std::unique_ptr<UiState> folderPlayer;
int PlaybackVram(const UiState& s){return s.store?s.store->Configuration().vramMiB:s.folderVramMiB;}
HWND VisibleCanvas(UiState& s){return s.separate&&IsWindowVisible(s.separate)?s.separate:s.canvas;}
void Request(UiState& s,const Item& item,bool next=false){if(!next&&(!s.current||s.current->item.id!=item.id))s.warned=false;RECT r{};GetClientRect(VisibleCanvas(s),&r);DecodeJob job{item,s.epoch,UINT(std::max(1L,r.right)),UINT(std::max(1L,r.bottom)),next};std::lock_guard<std::mutex> l(s.decodeMutex);if(!next){s.jobs.clear();if(s.decoding)s.decoding->Cancel();while(!s.results.empty())s.results.pop_front();}s.jobs.push_back(job);s.wake.notify_one();}
void RequestSelected(UiState& s){int at=ListView_GetNextItem(GetDlgItem(s.h,Entries),-1,LVNI_FOCUSED);if(at>=0&&at<int(s.items.size()))Request(s,s.items[at]);else if(s.current)Request(s,s.current->item);}
void Decoder(UiState& s){s.decoder=std::thread([&]{auto hr=RoInitialize(RO_INIT_MULTITHREADED);for(;;){DecodeJob job;auto progress=std::make_shared<Progress>();{std::unique_lock<std::mutex> l(s.decodeMutex);s.wake.wait(l,[&]{return s.stopping||!s.jobs.empty();});if(s.stopping)break;job=s.jobs.front();s.jobs.pop_front();s.decoding=progress;}
 perf::Context context(job.next?perf::Priority::Prefetch:perf::Priority::Foreground,[&]{progress->Check();});IoThread io(*progress);auto frame=std::make_shared<Frame>();frame->item=job.item;try{frame->source=s.store?s.store->Resolve(job.item,*progress):Resolved{job.item.path};auto w=job.width,h=job.height;uint64_t gpuBytes=uint64_t(PlaybackVram(s))*MiB/3;while(uint64_t(w)*h*4>gpuBytes&&(w>1||h>1)){w=std::max(1u,w/2);h=std::max(1u,h/2);}auto info=image::Inspect(frame->source.path,[&]{progress->Check();});frame->required=image::Estimate(info,w,h).total;frame->ram=ReserveDecode(frame->source.path,w,h,*progress,!job.next);auto budget=frame->ram->bytes;
 frame->pixels=DecodeImage(frame->source.path,w,h,budget,*progress);for(size_t at=3;at<frame->pixels.data.size();at+=4)frame->pixels.data[at]=255;ShrinkReservation(frame->ram,frame->pixels.data.size());if(!frame->source.cached)frame->source.hold.reset();}catch(const image::Error& e){frame->pixels={};frame->ram.reset();frame->failure=e.kind;if(e.required)frame->required=e.required;frame->error=winrt::to_hstring(e.what()).c_str();}catch(const std::exception& e){frame->pixels={};frame->ram.reset();frame->error=winrt::to_hstring(e.what()).c_str();}catch(...){frame->error=L"画像を表示できません。";}
 {std::lock_guard<std::mutex> l(s.decodeMutex);if(!progress->cancel)s.results.push_back({job,frame});s.decoding.reset();}}
 if(SUCCEEDED(hr))RoUninitialize();});}
void ResetTarget(UiState& s){s.bitmap.Reset();s.oldBitmap.Reset();s.nextBitmap.Reset();s.target.Reset();}
void Paint(HWND h,UiState& s){PAINTSTRUCT ps{};BeginPaint(h,&ps);RECT r{};GetClientRect(h,&r);if(r.right<=0||r.bottom<=0){EndPaint(h,&ps);return;}
 try{if(!s.factory)winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,s.factory.GetAddressOf()));if(!s.target){auto props=D2D1::RenderTargetProperties();props.dpiX=props.dpiY=96;auto hwnd=D2D1::HwndRenderTargetProperties(h,D2D1::SizeU(r.right,r.bottom));auto hr=s.factory->CreateHwndRenderTarget(props,hwnd,&s.target);if(FAILED(hr)){props.type=D2D1_RENDER_TARGET_TYPE_SOFTWARE;winrt::check_hresult(s.factory->CreateHwndRenderTarget(props,hwnd,&s.target));}}
 auto upload=[&](const std::shared_ptr<Frame>& frame,ComPtr<ID2D1Bitmap>& bitmap){if(!bitmap&&frame&&!frame->pixels.data.empty()){auto& p=frame->pixels;auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);winrt::check_hresult(s.target->CreateBitmap(D2D1::SizeU(p.width,p.height),p.data.data(),p.width*4,props,&bitmap));}};
 auto vram=uint64_t(PlaybackVram(s))*MiB;uint64_t needed=(s.current?s.current->pixels.data.size():0)+(s.previous?s.previous->pixels.data.size():0);if(needed>vram){s.previous.reset();s.oldBitmap.Reset();}upload(s.current,s.bitmap);upload(s.previous,s.oldBitmap);upload(s.next,s.nextBitmap);
 s.target->BeginDraw();auto background=h==s.canvas?ThemeBackground():RGB(0,0,0);s.target->Clear(D2D1::ColorF(GetRValue(background)/255.f,GetGValue(background)/255.f,GetBValue(background)/255.f));double t=s.previous?std::clamp(double(GetTickCount64()-s.changed)/s.playback.milliseconds,0.0,1.0):1.0;
 auto draw=[&](ID2D1Bitmap* b,float opacity,float shift){if(!b)return;auto size=b->GetSize();double scale=std::min(double(r.right)/size.width,double(r.bottom)/size.height);float w=float(size.width*scale),height=float(size.height*scale),x=(r.right-w)/2+shift,y=(r.bottom-height)/2;s.target->DrawBitmap(b,D2D1::RectF(x,y,x+w,y+height),opacity,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);};
 if(s.playback.effect==2&&s.oldBitmap){draw(s.oldBitmap.Get(),1,float(-t*r.right));draw(s.bitmap.Get(),1,float((1-t)*r.right));}else{draw(s.oldBitmap.Get(),1,0);draw(s.bitmap.Get(),float(t),0);}auto hr=s.target->EndDraw();if(hr==D2DERR_RECREATE_TARGET)ResetTarget(s);else winrt::check_hresult(hr);
 }catch(...){ResetTarget(s);FillRect(ps.hdc,&r,h==s.canvas?ThemeBrush():static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));if(s.current&&!s.current->pixels.data.empty()){auto& p=s.current->pixels;BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=p.width;info.bmiHeader.biHeight=-LONG(p.height);info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;double scale=std::min(double(r.right)/p.width,double(r.bottom)/p.height);int w=int(p.width*scale),height=int(p.height*scale);SetStretchBltMode(ps.hdc,HALFTONE);StretchDIBits(ps.hdc,(r.right-w)/2,(r.bottom-height)/2,w,height,0,0,p.width,p.height,p.data.data(),&info,DIB_RGB_COLORS,SRCCOPY);}}
 auto message=s.current?(s.current->error.empty()?s.current->source.message:s.current->error):L"画像を選択してください。";if(!message.empty()){RECT label{10,8,r.right-10,std::min(100L,r.bottom)};SetBkMode(ps.hdc,TRANSPARENT);SetTextColor(ps.hdc,h==s.canvas?ThemeForeground():RGB(255,255,255));auto old=SelectObject(ps.hdc,UiFont());DrawTextW(ps.hdc,message.c_str(),int(message.size()),&label,DT_WORDBREAK|DT_NOPREFIX);SelectObject(ps.hdc,old);}EndPaint(h,&ps);
}
void SetFrame(UiState& s,std::shared_ptr<Frame> frame){bool same=s.current&&s.current->item.id==frame->item.id;auto prefetched=frame==s.next?s.nextBitmap:ComPtr<ID2D1Bitmap>{};s.previous=s.current;s.oldBitmap=s.bitmap;s.bitmap=prefetched;s.nextBitmap.Reset();s.current=std::move(frame);s.changed=GetTickCount64();if(!same)s.displayed=s.changed;if(same||s.playback.effect==0||!s.current->error.empty()){s.previous.reset();s.oldBitmap.Reset();}InvalidateRect(VisibleCanvas(s),nullptr,FALSE);}
void Advance(UiState&,int);
void UpdatePlayback(UiState& s,uint64_t now){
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
            if(!s.folderPlayback)SetDlgItemTextW(s.h,Info,frame->error.c_str());
            if(!s.warned&&frame->failure==image::Failure::Budget){
                s.warned=true;
                if(!s.inspect&&EnsureMemory(VisibleCanvas(s),frame->required)){++s.epoch;s.previous.reset();s.next.reset();Request(s,frame->item);}
            }
        }else if(s.playing&&s.at+1<int(s.playlist.size()))Request(s,s.playlist[s.at+1],true);
    }
    now=GetTickCount64();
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
void RegisterCanvasClass();
LRESULT CALLBACK CanvasProc(HWND h,UINT m,WPARAM w,LPARAM l){auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,GWLP_USERDATA));if(m==WM_NCCREATE){s=static_cast<UiState*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s));}if(!s)return DefWindowProcW(h,m,w,l);
 if((h==s->canvas&&m==WM_PAINT)||m==WM_PRINTCLIENT||m==WM_PRINT){PAINTSTRUCT paint{};auto dc=m==WM_PAINT?BeginPaint(h,&paint):reinterpret_cast<HDC>(w);RECT rect{};GetClientRect(h,&rect);FillRect(dc,&rect,h==s->canvas?ThemeBrush():static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));if(s->current&&!s->current->pixels.data.empty())DrawPreviewBitmap(dc,rect,s->current->pixels,s->current->pixels.data.data());else{SetBkMode(dc,TRANSPARENT);SetTextColor(dc,ThemeForeground());auto old=SelectObject(dc,UiFont());auto message=s->current?s->current->error:L"画像プレビュー";DrawTextW(dc,message.c_str(),-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);SelectObject(dc,old);}if(m==WM_PAINT)EndPaint(h,&paint);return 0;}

 if(m==WM_DPICHANGED){auto rect=reinterpret_cast<RECT*>(l);if(h==s->separate)SetWindowPos(h,nullptr,rect->left,rect->top,rect->right-rect->left,rect->bottom-rect->top,SWP_NOACTIVATE|SWP_NOZORDER);return 0;}if(m==WM_PAINT){Paint(h,*s);return 0;}if(m==WM_ERASEBKGND)return 1;if(m==WM_SIZE){if(h==VisibleCanvas(*s)){RECT r{};GetClientRect(h,&r);if(s->target&&FAILED(s->target->Resize(D2D1::SizeU(std::max(1L,r.right),std::max(1L,r.bottom)))))ResetTarget(*s);++s->epoch;s->next.reset();s->nextBitmap.Reset();{std::lock_guard<std::mutex> lock(s->decodeMutex);s->jobs.clear();if(s->decoding)s->decoding->Cancel();}s->resizeDue=GetTickCount64()+200;InvalidateRect(h,nullptr,FALSE);}return 0;}
 if(s->folderPlayback){
    if(m==WM_TIMER){UpdatePlayback(*s,GetTickCount64());return 0;}
    if(m==WM_CLOSE||(m==WM_KEYDOWN&&w==VK_ESCAPE)){PostMessageW(app.window,WM_APP+36,reinterpret_cast<WPARAM>(h),0);return 0;}
 }
 if(m==WM_LBUTTONUP){Advance(*s,1);return 0;}if(m==WM_RBUTTONUP){Advance(*s,-1);return 0;}if(m==WM_KEYDOWN){if(!s->playback.presentation&&(w==VK_RIGHT||w==VK_SPACE))Advance(*s,1);if(!s->playback.presentation&&w==VK_LEFT)Advance(*s,-1);if(w==VK_ESCAPE&&s->separate){if(s->fullscreen)SendMessageW(s->h,WM_COMMAND,FullScreen,0);else if(s->embedded)SendMessageW(s->separate,WM_CLOSE,0,0);else SendMessageW(s->h,WM_COMMAND,Detach,0);}return 0;}
 if(m==WM_CLOSE&&h==s->separate){if(s->embedded){s->playing=false;ShowWindow(h,SW_HIDE);ShowWindow(s->canvas,SW_SHOW);ResetTarget(*s);++s->epoch;RequestSelected(*s);}else SendMessageW(s->h,WM_COMMAND,Detach,0);return 0;}return DefWindowProcW(h,m,w,l);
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
void PublishList(UiState& s,const std::vector<std::wstring>* picked=nullptr){
 if(!s.list)return;RememberDirectory();viewedList=s.list;CancelSearch();ResetCategoryView();app.categoryMode=0;app.displayCategoryMode=0;app.mylistView=true;
 auto selection=picked?*picked:SelectedFiles();app.allFiles.clear();for(auto& item:s.items)app.allFiles.push_back(item.path);app.restoreSelection=selection;CommitDisplay(app.allFiles,L"",true);
 auto list=std::find_if(s.lists.begin(),s.lists.end(),[&](auto& row){return row.id==s.list;});if(list!=s.lists.end()){viewedName=list->name;SetWindowTextW(app.path,(L"マイリスト："+list->name).c_str());}UpdateWindowTitle();
}
void Refresh(UiState& s,Id preserve=0){
 s.refreshing=true;s.lists=s.store->Lists();auto combo=GetDlgItem(s.h,Lists);SendMessageW(combo,CB_RESETCONTENT,0,0);int selection=-1;
 for(size_t i=0;i<s.lists.size();++i){SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s.lists[i].name.c_str()));if(s.lists[i].id==s.list)selection=int(i);}
 if(selection<0&&!s.lists.empty()&&(s.editing||s.list)){selection=0;s.list=s.lists[0].id;}SendMessageW(combo,CB_SETCURSEL,selection,0);
 if(selection>=0){s.playback=s.lists[selection].playback;SetDlgItemTextW(s.h,Name,s.lists[selection].name.c_str());}else{s.list=0;SetDlgItemTextW(s.h,Name,L"");}
 s.items=s.list?s.store->Items(s.list):std::vector<Item>{};
 if(s.current&&(s.current->item.list!=s.list||!s.store->Current(s.current->item.id,s.current->item.generation))){s.current.reset();s.previous.reset();s.next.reset();s.playlist.clear();s.playing=false;++s.epoch;ResetTarget(s);InvalidateRect(VisibleCanvas(s),nullptr,FALSE);}
 s.grid->Reset(s.editing?s.items:std::vector<Item>{});s.refreshing=false;s.detailsDue=0;if(s.embedded&&!s.editing&&app.mylistView&&viewedList==s.list)PublishList(s);
 auto viewed=std::find_if(s.lists.begin(),s.lists.end(),[](auto& row){return row.id==viewedList;});if(viewed!=s.lists.end())viewedName=viewed->name;else{viewedList=0;viewedName.clear();}UpdateWindowTitle();
 for(size_t i=0;i<s.items.size();++i)if(s.items[i].id==preserve)ListView_SetItemState(GetDlgItem(s.h,Entries),int(i),LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
}
void BeginDraft(UiState& s,const std::vector<std::wstring>& selected){
 s.editing=true;s.createSelected=true;s.selected=selected;s.list=0;s.items.clear();s.grid->Reset(s.items);
 SetDlgItemTextW(s.h,Name,L"新しいマイリスト");SetDlgItemTextW(s.h,Actions,L"作成して登録");
 for(int control:{Lists,ImageActions,PlayActions,ZipActions})EnableWindow(GetDlgItem(s.h,control),FALSE);
 SetDlgItemTextW(s.h,Info,L"名前を入力し［作成して登録］を押すと、選択画像を新しいリストへ登録します。");UpdateWindowTitle();
}
void UpdateManagement(UiState& s){
 auto list=GetDlgItem(s.h,Entries);int at=ListView_GetNextItem(list,-1,LVNI_FOCUSED);std::wstring text=L"マイリスト管理\r\n\r\n画像を選択してください。\r\n\r\nサムネイルのドラッグで順序変更。\r\n右クリックで移動・キャッシュ・参照先操作。";
 if(at>=0&&at<int(s.items.size())){auto& item=s.items[at];auto state=s.grid->State(at);if(s.current&&s.current->item.id==item.id)state=s.current->error.empty()?s.current->source.message:s.current->error;
  FILETIME utc{},local{};SYSTEMTIME time{};ULARGE_INTEGER ticks{};ticks.QuadPart=(uint64_t(item.registered)+11644473600000ULL)*10000;utc={ticks.LowPart,ticks.HighPart};FileTimeToLocalFileTime(&utc,&local);FileTimeToSystemTime(&local,&time);wchar_t date[64]{};swprintf_s(date,L"%04u-%02u-%02u %02u:%02u:%02u",time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond);
  text=L"登録順: "+std::to_wstring(at+1)+L" / "+std::to_wstring(s.items.size())+L"\r\n登録日時: "+date+L"\r\nキャッシュ登録: "+(item.sha.empty()?L"なし":L"あり")+L"\r\n参照状態: "+state+L"\r\n\r\nファイル名\r\n"+fs::path(item.path).filename().wstring()+L"\r\n\r\n参照先\r\n"+item.path+L"\r\n\r\n撮影日時: "+item.date;
 }
 auto detail=GetDlgItem(s.h,ManagementInfo);if(Text(detail)!=text)SetWindowTextW(detail,text.c_str());
}
std::vector<Item> Selection(UiState& s){std::vector<Item> out;auto list=s.embedded&&!s.editing?app.list:GetDlgItem(s.h,Entries);if(!list||(!s.editing&&(!app.mylistView||viewedList!=s.list)))return out;for(int at=-1;(at=ListView_GetNextItem(list,at,LVNI_SELECTED))>=0;)if(s.editing){if(at<int(s.items.size()))out.push_back(s.items[at]);}else if(at<int(app.files.size())){auto found=std::find_if(s.items.begin(),s.items.end(),[&](auto& item){return Same(item.path,app.files[at]);});if(found!=s.items.end())out.push_back(*found);}return out;}
void Busy(UiState& s,const std::function<std::wstring(Progress&)>& work){Need(!s.busy,"別のマイリスト処理を実行中です。");s.progress.cancel=false;s.progress.done=0;s.progress.total=0;s.operation=std::async(std::launch::async,[work,&s]{auto hr=RoInitialize(RO_INIT_MULTITHREADED);IoThread io(s.progress);std::wstring result;try{winrt::check_hresult(hr);result=work(s.progress);}catch(const std::exception& e){result=s.progress.cancel?L"中止しました。完了分と未確定データは保全します。":winrt::to_hstring(e.what()).c_str();}catch(...){result=s.progress.cancel?L"中止しました。完了分と未確定データは保全します。":L"処理に失敗しました。復旧記録と元データは保持します。";}if(SUCCEEDED(hr))RoUninitialize();return result;});s.busy=true;SetDlgItemTextW(s.h,Info,L"処理中（中止できます）");EnableWindow(GetDlgItem(s.h,Stop),TRUE);for(int id:std::array<int,7>{Lists,Name,RenameList,Actions,ImageActions,ZipActions,Settings})EnableWindow(GetDlgItem(s.h,id),FALSE);}
// File counts are independent of Progress::done, which cache copying uses as bytes.
struct RegistrationSnapshot {
 size_t done=0,total=0,added=0,duplicates=0,failed=0,cached=0,cacheDone=0,cacheTotal=0;
 bool caching=false;std::wstring file;
};
struct RegistrationStatus {
 std::mutex mutex;RegistrationSnapshot value;
 RegistrationSnapshot Read(){std::lock_guard<std::mutex> lock(mutex);return value;}
 template<class F>void Update(F f){std::lock_guard<std::mutex> lock(mutex);f(value);}
};
std::wstring RegisterImages(const std::shared_ptr<Store>& store,Id list,const std::vector<std::wstring>& files,Progress& p,RegistrationStatus& status){
 status.Update([&](auto& v){v={};v.total=files.size();});std::wstring failures;
 for(auto& file:files){
  p.Check();status.Update([&](auto& v){v.file=fs::path(file).filename().wstring();});
  try{auto added=store->Add(list,{file},p);status.Update([&](auto& v){v.added+=added;v.duplicates+=added?0:1;++v.done;});}
  catch(const std::exception& e){p.Check();status.Update([](auto& v){++v.failed;++v.done;});failures+=fs::path(file).filename().wstring()+L": "+winrt::to_hstring(e.what()).c_str()+L"\r\n";}
 }
 if(store->Configuration().automatic){
  auto rows=store->Items(list);rows.erase(std::remove_if(rows.begin(),rows.end(),[](const auto& item){return !item.sha.empty();}),rows.end());
  status.Update([&](auto& v){v.caching=true;v.cacheTotal=rows.size();v.file.clear();});
  for(auto& item:rows){p.Check();status.Update([&](auto& v){v.file=fs::path(item.path).filename().wstring();});
   try{if(store->CacheItem(item.id,p))status.Update([](auto& v){++v.cached;});}
   catch(const std::exception& e){p.Check();failures+=fs::path(item.path).filename().wstring()+L": "+winrt::to_hstring(e.what()).c_str()+L"\r\n";}
   status.Update([](auto& v){++v.cacheDone;});
  }
 }
 auto v=status.Read();return L"登録完了：登録 "+std::to_wstring(v.added)+L"件／重複スキップ "+std::to_wstring(v.duplicates)+L"件／失敗 "+std::to_wstring(v.failed)+L"件。自動キャッシュ "+std::to_wstring(v.cached)+L"件。"+(failures.empty()?L"":L"\r\n"+failures);
}
void Advance(UiState& s,int delta){if(s.playlist.empty())return;int to=s.at+delta;if(to<0)return;if(to>=int(s.playlist.size())){if(!s.playback.repeat){s.playing=false;return;}to=0;if(s.playback.random&&s.playlist.size()>1){auto last=s.playlist.back().id;std::shuffle(s.playlist.begin(),s.playlist.end(),std::mt19937(std::random_device{}()));if(s.playlist.front().id==last)std::swap(s.playlist[0],s.playlist[1]);}}s.at=to;if(s.next&&s.next->item.id==s.playlist[to].id){SetFrame(s,s.next);s.next.reset();if(to+1<int(s.playlist.size()))Request(s,s.playlist[to+1],true);}else{++s.epoch;s.next.reset();Request(s,s.playlist[to]);}}
void BeginPlay(UiState& s){Need(s.list!=0,"リストを作成してください。");s.playlist=s.store->Items(s.list,s.playback.order);Need(!s.playlist.empty(),"画像が登録されていません。");if(s.playback.random)std::shuffle(s.playlist.begin(),s.playlist.end(),std::mt19937(std::random_device{}()));s.at=0;s.playing=true;s.paused=false;++s.epoch;s.next.reset();Request(s,s.playlist[0]);}
void Layout(HWND h,UiState& s){
 if(s.embedded&&app.shellPane){
    auto main=GuiShellContent(),panel=GuiShellPanel();int bh=UiControlHeight(),row=bh+6,top=panel.top+8+3*row;
    MoveWindow(s.grid->Window(),main.left,main.top,std::max(1L,main.right-main.left),std::max(1L,main.bottom-main.top),FALSE);
    int y=top-GuiShellScroll(),width=std::max(1L,panel.right-panel.left-16);
    auto put=[&](int id,int height){MoveWindow(GetDlgItem(h,id),panel.left+8,y,width,height,FALSE);y+=height+6;};
    if(s.editing){put(Lists,bh*8);y-=bh*7;put(Name,bh);put(RenameList,bh);}
    SetDlgItemTextW(h,IDCANCEL,L"一覧に戻る／編集モード：OFF");
    if(s.editing){put(IDCANCEL,bh);put(Actions,bh);}int columns=width>=UiTextWidth(L"容量設定")*2+36?2:1;int cell=(width-6*(columns-1))/columns;int action=0;for(int id:{ImageActions,PlayActions,ZipActions,Settings}){MoveWindow(GetDlgItem(h,id),panel.left+8+(action%columns)*(cell+6),y+(action/columns)*(bh+6),cell,bh,FALSE);++action;}y+=((4+columns-1)/columns)*(bh+6);
    MoveWindow(s.canvas,panel.left+8,y,width,150,FALSE);if(s.editing)y+=156;
    ShowWindow(s.canvas,s.separate&&IsWindowVisible(s.separate)?SW_HIDE:SW_SHOW);
    if(s.editing)put(ManagementInfo,100);put(Info,bh*2);put(Stop,bh);
    bool controlsVisible=app.shellCategory==2&&!app.shellCollapsed&&app.layout!=L"none";
    for(int id:std::array<int,11>{Lists,Name,Actions,ImageActions,PlayActions,ZipActions,Info,Stop,Settings,ManagementInfo,IDCANCEL})ShowWindow(GetDlgItem(h,id),controlsVisible&&(s.editing||(id!=Lists&&id!=Name&&id!=Actions&&id!=ManagementInfo&&id!=IDCANCEL))?SW_SHOW:SW_HIDE);
    ShowWindow(GetDlgItem(h,RenameList),controlsVisible&&s.editing?SW_SHOW:SW_HIDE);ShowWindow(s.grid->Window(),s.editing?SW_SHOW:SW_HIDE);
    ShowWindow(s.canvas,controlsVisible&&s.editing&&!(s.separate&&IsWindowVisible(s.separate))?SW_SHOW:SW_HIDE);
    // Keep a common parent for notifications, clipping only the main image area
    // and the management controls. Other shell categories remain interactive.
    auto region=s.editing?CreateRectRgn(main.left,main.top,main.right,main.bottom):CreateRectRgn(0,0,0,0);
    if(app.shellCategory==2&&!app.shellCollapsed&&app.layout!=L"none"){
        auto controls=CreateRectRgn(panel.left,top,panel.right,panel.bottom);CombineRgn(region,region,controls,RGN_OR);DeleteObject(controls);
    }
    SetWindowRgn(h,region,TRUE);return;
 }
 ShowWindow(GetDlgItem(h,RenameList),SW_HIDE);RECT r{};GetClientRect(h,&r);int height=UiControlHeight(),row=height+8;MoveWindow(GetDlgItem(h,Lists),10,10,std::max(80L,r.right/2-15),height*8,TRUE);MoveWindow(GetDlgItem(h,Name),r.right/2,10,r.right/2-10,height,TRUE);
 const int ids[]{IDCANCEL,Actions,ImageActions,PlayActions,ZipActions,Settings};int first=s.embedded?0:1,count=int(ARRAYSIZE(ids))-first;int columns=std::clamp(int((r.right-20)/std::max(100,height*4)),1,count),w=(r.right-20-(columns-1)*10)/columns;
 for(int i=0;i<count;++i)MoveWindow(GetDlgItem(h,ids[first+i]),10+(i%columns)*(w+10),row+10+(i/columns)*row,w,height,TRUE);
 int top=(1+(count+columns-1)/columns)*row+10,bottom=r.bottom-row-12,side=std::clamp(app.sideWidth,180,std::max(180,int(r.right)/2)),split=std::max(160,int(r.right)-side-18),right=std::max(1,int(r.right)-split-10),available=std::max(1,bottom-top);
 MoveWindow(GetDlgItem(h,Entries),10,top,split-18,available,TRUE);int preview=std::min(std::max(40,available/2),right*9/16);
 MoveWindow(s.canvas,split,top,right,preview,TRUE);ShowWindow(s.canvas,s.separate&&IsWindowVisible(s.separate)?SW_HIDE:SW_SHOW);
 MoveWindow(GetDlgItem(h,ManagementInfo),split,top+preview+8,right,std::max(1,available-preview-8),TRUE);
 MoveWindow(GetDlgItem(h,Info),10,r.bottom-row-2,r.right-130,height,TRUE);MoveWindow(GetDlgItem(h,Stop),r.right-110,r.bottom-row-2,100,height,TRUE);
}
void ToggleSeparate(UiState& s){if(s.embedded&&s.separate){ShowWindow(s.separate,SW_SHOW);ShowWindow(s.canvas,SW_HIDE);ResetTarget(s);SetForegroundWindow(s.separate);++s.epoch;RequestSelected(s);return;}ResetTarget(s);if(s.separate){auto h=s.separate;s.separate=nullptr;s.fullscreen=false;DestroyWindow(h);ShowWindow(s.canvas,SW_SHOW);}else{auto context=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);s.separate=CreateWindowExW(0,L"KuniMyListCanvas",L"マイリスト・スライドショウ",WS_OVERLAPPEDWINDOW,100,100,960,640,s.embedded?app.window:s.h,nullptr,GetModuleHandleW(nullptr),&s);if(context)SetThreadDpiAwarenessContext(context);ShowWindow(s.canvas,SW_HIDE);ShowWindow(s.separate,SW_SHOW);SetFocus(s.separate);}++s.epoch;s.next.reset();s.resizeDue=0;RequestSelected(s);InvalidateRect(VisibleCanvas(s),nullptr,FALSE);}
void RepairMenu(UiState& s){auto rows=s.store->Broken();if(rows.empty()){SetDlgItemTextW(s.h,Info,L"参照切れのキャッシュはありません。");return;}TASKDIALOG_BUTTON buttons[]{{1,L"すべて復元"},{2,L"すべて削除"},{3,L"すべて指定"},{4,L"キャンセル"}};TASKDIALOGCONFIG c{sizeof(c)};c.hwndParent=s.h;c.pszWindowTitle=L"参照切れキャッシュ";c.pszMainInstruction=L"参照切れ画像があります。復元しますか？";auto body=std::to_wstring(rows.size())+L"件。削除すると唯一の画像データを失う可能性があります。登録項目は保持します。";c.pszContent=body.c_str();c.pButtons=buttons;c.cButtons=4;c.nDefaultButton=4;c.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION;int choice=4;TaskDialogIndirect(&c,&choice,nullptr,nullptr);
 if(choice==1){auto folder=Pick(s.h,true,false,L"復元先フォルダー");if(folder.empty())return;auto store=s.store;Busy(s,[store,rows,folder](Progress& p){size_t n=0;std::wstring failures;for(auto& row:rows)try{p.Check();store->Restore(row.id,AvailableName(folder,fs::path(row.path).filename().wstring()),p);++n;}catch(const std::exception& e){p.Check();failures+=fs::path(row.path).filename().wstring()+L": "+winrt::to_hstring(e.what()).c_str()+L"\r\n";}return std::to_wstring(n)+L"件復元。"+failures;});}
 if(choice==2){if(MessageBoxW(s.h,L"唯一の画像データを失う可能性があります。対象キャッシュとの対応をすべて解除しますか？他項目で必要な共用データは保持します。",L"削除確認",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;auto store=s.store;Busy(s,[store,rows](Progress& p){for(auto& r:rows){p.Check();store->DropCache(r.id);}return L"対象キャッシュとの対応を解除しました。";});}
 if(choice==3&&EditBulk(s.h,s.store,rows))Refresh(s);
}
void Bulk(UiState& s){auto rows=Selection(s);if(rows.empty())rows=s.store->Broken();Need(!rows.empty(),"指定する項目を選択してください。");s.playing=false;++s.epoch;s.current.reset();s.previous.reset();s.next.reset();ResetTarget(s);{std::lock_guard<std::mutex> l(s.decodeMutex);s.jobs.clear();if(s.decoding)s.decoding->Cancel();}if(EditBulk(s.h,s.store,rows)){Refresh(s);SetDlgItemTextW(s.h,Info,L"一括指定を確定しました。");}InvalidateRect(VisibleCanvas(s),nullptr,FALSE);}
void Action(UiState& s,int id){if(id==Stop){s.progress.Cancel();SetDlgItemTextW(s.h,Info,L"中止待ち（完了分と未確定データは保全します）");return;}if(id==Detach){ToggleSeparate(s);return;}if(id==FullScreen){if(!s.separate)ToggleSeparate(s);if(!s.fullscreen){GetWindowRect(s.separate,&s.restoreRect);MONITORINFO m{sizeof(m)};GetMonitorInfoW(MonitorFromWindow(s.separate,MONITOR_DEFAULTTONEAREST),&m);SetWindowLongPtrW(s.separate,GWL_STYLE,WS_POPUP|WS_VISIBLE);SetWindowPos(s.separate,HWND_TOP,m.rcMonitor.left,m.rcMonitor.top,m.rcMonitor.right-m.rcMonitor.left,m.rcMonitor.bottom-m.rcMonitor.top,SWP_FRAMECHANGED);}else{SetWindowLongPtrW(s.separate,GWL_STYLE,WS_OVERLAPPEDWINDOW|WS_VISIBLE);SetWindowPos(s.separate,nullptr,s.restoreRect.left,s.restoreRect.top,s.restoreRect.right-s.restoreRect.left,s.restoreRect.bottom-s.restoreRect.top,SWP_FRAMECHANGED|SWP_NOZORDER);}s.fullscreen=!s.fullscreen;return;}
 if(id==Next){Advance(s,1);return;}if(id==Previous){Advance(s,-1);return;}if(id==Pause){s.paused=!s.paused;s.displayed=GetTickCount64();return;}if(id==Play){if(s.embedded)ToggleSeparate(s);BeginPlay(s);return;}Need(!s.busy,"別の処理が実行中です。");auto chosen=Selection(s);auto store=s.store;
 if(id==NewList){s.list=store->Create(Text(GetDlgItem(s.h,Name)).empty()?L"新しいマイリスト":Text(GetDlgItem(s.h,Name)));Refresh(s);if(s.createSelected){s.createSelected=false;SetDlgItemTextW(s.h,Actions,L"リスト ▼");for(int control:{Lists,ImageActions,PlayActions,ZipActions})EnableWindow(GetDlgItem(s.h,control),TRUE);Action(s,AddSelected);}return;}
 if(id==RenameList){Need(s.editing,"名前の変更は編集モードで行ってください。");Need(s.list!=0,"リストを選択してください。");store->Rename(s.list,Text(GetDlgItem(s.h,Name)));Refresh(s);return;}
 if(id==DeleteList){if(s.list&&MessageBoxW(s.h,L"リストを削除しますか？元画像は削除しません。",L"リスト削除",MB_YESNO|MB_DEFBUTTON2)==IDYES){s.playing=false;++s.epoch;store->RemoveList(s.list);s.current.reset();s.next.reset();s.previous.reset();ResetTarget(s);Refresh(s);}return;}
 if(id==PlaySettings){Need(s.list!=0,"リストを選択してください。");s.playback=EditPlayback(s.h,s.playback);store->Settings(s.list,s.playback);return;}
 if(id==Settings){ShowCacheConfiguration(s.h);store->Configure(LoadConfig(AppDirectory()));s.previous.reset();s.next.reset();ResetTarget(s);++s.epoch;if(s.current)Request(s,s.current->item);return;}
 if(id==RecoverOperations){Busy(s,[store](Progress& p){store->RetryRecovery(&p);auto remaining=store->PendingOperations();std::wstring message=L"未完了の復旧記録 "+std::to_wstring(remaining.size())+L"件。\r\n";for(auto& row:remaining)message+=row+L"\r\n";return message;});return;}
 if(id==Repair){RepairMenu(s);return;}if(id==BulkSpecify){Bulk(s);return;}
 if(id==AddSelected||id==AddFiles){Need(s.list!=0,"リストを作成してください。");auto files=id==AddSelected?(s.embedded&&!s.editing?SelectedFiles():s.selected):PickImages(s.h);Need(!files.empty(),"追加する画像を選択してください。");RegisterSelected(s.h,s.list,files);Refresh(s);return;}
 if(id==RemoveEntry){for(auto& row:chosen)store->RemoveItem(row.id);Refresh(s);return;}
 if(id==MoveUp||id==MoveDown){Need(chosen.size()==1,"移動する画像を1枚選択してください。");store->Move(chosen[0].id,id==MoveUp?-1:1);Refresh(s,chosen[0].id);return;}
 if(id==CacheImages){if(chosen.empty())chosen=s.items;Need(!chosen.empty(),"キャッシュする画像がありません。");Busy(s,[store,chosen](Progress& p){size_t n=0;std::wstring failures;for(auto& row:chosen)try{p.Check();if(store->CacheItem(row.id,p))++n;}catch(const std::exception& e){p.Check();failures+=fs::path(row.path).filename().wstring()+L": "+winrt::to_hstring(e.what()).c_str()+L"\r\n";}return std::to_wstring(n)+L"件キャッシュ。"+failures;});return;}
 if(id==DeleteCache){Need(!chosen.empty(),"画像を選択してください。");if(MessageBoxW(s.h,L"キャッシュとの対応を解除しますか？参照切れの場合、唯一の画像データを失う可能性があります。登録項目は残します。",L"キャッシュ削除",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES)return;Busy(s,[store,chosen](Progress& p){for(auto& row:chosen){p.Check();store->DropCache(row.id);}return L"キャッシュとの対応を解除しました。";});return;}
 if(id==SpecifyImage){Need(chosen.size()==1,"画像を1枚選択してください。");auto path=Pick(s.h,false,false,L"新しい参照先（旧画像とのSHA一致は不要）",L"*.png;*.jpg;*.jpeg;*.webp");if(path.empty())return;auto row=chosen[0];Busy(s,[store,row,path](Progress& p){store->Specify(row.id,path,p);return L"参照先を更新しました。";});return;}
 if(id==RestoreImages){Need(!chosen.empty(),"復元する画像を選択してください。");auto folder=Pick(s.h,true,false,L"復元先フォルダー");if(folder.empty())return;Busy(s,[store,chosen,folder](Progress& p){size_t n=0;std::wstring failures;for(auto& row:chosen)try{p.Check();store->Restore(row.id,AvailableName(folder,fs::path(row.path).filename().wstring()),p);++n;}catch(const std::exception& e){p.Check();failures+=fs::path(row.path).filename().wstring()+L": "+winrt::to_hstring(e.what()).c_str()+L"\r\n";}return std::to_wstring(n)+L"件復元。"+failures;});return;}
 if(id==ExportList||id==ImportList){SevenZipOptions options;std::wstring secret;if(!PrepareSevenZip(options,secret))return;options.seven=false;options.encryptNames=false;if(id==ExportList){Need(s.list!=0,"リストを選択してください。");if(app.editing&&app.editorUi.Read().Changed()&&!s.inspect&&MessageBoxW(s.h,L"本体に未保存の編集があります。保存済みの画像とメタデータだけを書き出します。続けますか？保存する場合はキャンセルし、本体で保存してから再実行してください。",L"未保存の変更",MB_YESNO|MB_ICONINFORMATION|MB_DEFBUTTON2)!=IDYES)return;auto path=Pick(s.h,false,true,L"マイリストZIPの新規保存先",L"*.zip");if(path.empty())return;if(fs::path(path).extension().empty())path+=L".zip";auto list=s.list;Busy(s,[store,list,path,options,secret](Progress& p){ExportZip(*store,list,path,options,secret,p);return L"ZIPを書き出しました。";});}else{auto zip=Pick(s.h,false,false,L"マイリストZIP",L"*.zip");if(zip.empty())return;if(ZipNeedsPassword(zip)){Need(options.enabled,"暗号化ZIPには7-Zip連携を有効にしてください。");Form password{L"ZIPパスワード",{{L"パスワード（起動中のみ使用・保存しません）",secret}}};if(!EditForm(s.h,password))return;secret=password.fields[0].second;ValidateSevenZipPassword(options,secret);}auto parent=Pick(s.h,true,false,L"取込み先の親フォルダー（新しいサブフォルダーを作成）");if(parent.empty())return;auto destination=AvailableName(parent,L"MyListImport");Busy(s,[store,zip,destination,options,secret](Progress& p){ImportZip(*store,zip,destination,options,secret,p);return L"画像展開とリスト登録が完了しました。";});}return;}
}
void Menu(HWND h,UiState& s,int id){auto menu=CreatePopupMenu();auto chosen=Selection(s);auto add=[&](int n,const wchar_t* label){bool enabled=true;
 if(n==RenameList)enabled=s.editing&&s.list;
 if(n==Play||n==PlaySettings||n==ExportList||n==AddFiles)enabled=s.list!=0;
 if(n==AddSelected)enabled=s.list&&!(s.embedded&&!s.editing?SelectedFiles():s.selected).empty();
 if(n==Detach||n==FullScreen)enabled=!s.items.empty();
 if(n==RemoveEntry||n==DeleteCache)enabled=!chosen.empty();
 if(n==MoveUp||n==MoveDown||n==SpecifyImage)enabled=chosen.size()==1;
 if(n==CacheImages)enabled=!s.items.empty();
 if(n==RestoreImages)enabled=!chosen.empty();
 if(n==BulkSpecify||n==Repair)enabled=s.list!=0;
 if(n==Pause||n==Next||n==Previous)enabled=!s.playlist.empty();
 if(s.busy&&n!=Pause&&n!=Next&&n!=Previous)enabled=false;
 AppendMenuW(menu,MF_STRING|(enabled?0:MF_GRAYED),n,label);};if(id==Actions&&s.createSelected){Action(s,NewList);return;}if(id==Actions){add(NewList,L"新規（右上の名前欄を使用）");add(RenameList,L"名前を変更（右上の名前欄を使用）");add(DeleteList,L"リストを削除");add(RecoverOperations,L"未完了の復旧記録を再確認…");}if(id==ImageActions){add(AddSelected,L"本体で選択した画像を登録");add(AddFiles,L"ファイルを選んで登録…");add(RemoveEntry,L"登録解除");add(MoveUp,L"上へ");add(MoveDown,L"下へ");add(CacheImages,L"今すぐキャッシュ（未選択ならリスト全体）");add(RestoreImages,L"復元…");add(SpecifyImage,L"参照先を指定…");add(BulkSpecify,L"参照先を一括指定…");add(DeleteCache,L"キャッシュ削除…");add(Repair,L"参照切れを整理…");}if(id==PlayActions){add(Play,L"再生／先頭から");add(Pause,L"一時停止／再開");add(Next,L"次へ（画像左クリック）");add(Previous,L"前へ（画像右クリック）");add(Detach,s.embedded?L"画像表示ウィンドウを開く":s.separate?L"本体内へ戻す":L"別ウィンドウに分離");add(FullScreen,L"全画面／解除");add(PlaySettings,L"スライドショウ設定…");}if(id==ZipActions){add(ExportList,L"画像とリスト設定をZIPへ…");add(ImportList,L"ZIPから取込み…");}RECT r{};GetWindowRect(GetDlgItem(h,id),&r);auto action=TrackUiMenu(menu,TPM_RETURNCMD,r.left,r.bottom,h,nullptr);DestroyMenu(menu);if(action)Action(s,action);}
void MoveThumbnail(UiState& s,int from,int to){
 if(s.busy||from<0||to<0||from>=int(s.items.size())||to>=int(s.items.size())||from==to)return;
 auto item=s.items[from];s.playing=false;++s.epoch;s.store->Move(item.id,to-from);Refresh(s,item.id);SetDlgItemTextW(s.h,Info,L"登録順を変更しました。");ListView_EnsureVisible(GetDlgItem(s.h,Entries),to,FALSE);
}
LRESULT CALLBACK GridInput(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data){
 auto s=reinterpret_cast<UiState*>(data);
 if(ImageGridWheel(m,w))return 0;
 if(m==WM_RBUTTONDOWN||m==WM_RBUTTONDBLCLK){LVHITTESTINFO hit{};hit.pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};int at=ListView_HitTest(h,&hit);if(at<0){SetFocus(h);return 0;}if(ListView_GetItemState(h,at,LVIS_SELECTED)&LVIS_SELECTED){SetFocus(h);ListView_SetItemState(h,at,LVIS_FOCUSED,LVIS_FOCUSED);return 0;}}
 if(m==WM_CONTEXTMENU&&!s->busy){POINT point{GET_X_LPARAM(l),GET_Y_LPARAM(l)};if(point.x==-1&&point.y==-1){point={8,8};ClientToScreen(h,&point);}auto menu=CreatePopupMenu();for(auto entry:std::vector<std::pair<int,const wchar_t*>>{{MoveUp,L"前へ移動"},{MoveDown,L"後ろへ移動"},{RemoveEntry,L"リストから登録解除"},{CacheImages,L"今すぐキャッシュ"},{RestoreImages,L"復元…"},{SpecifyImage,L"参照先を指定…"},{BulkSpecify,L"参照先を一括指定…"}})AppendMenuW(menu,MF_STRING,entry.first,entry.second);auto action=TrackUiMenu(menu,TPM_RETURNCMD,point.x,point.y,s->h,nullptr);DestroyMenu(menu);if(action)try{Action(*s,action);}catch(const std::exception& e){SetDlgItemTextW(s->h,Info,winrt::to_hstring(e.what()).c_str());}return 0;}
 if(m==WM_MOUSEMOVE&&s->dragging>=0){LVHITTESTINFO hit{};hit.pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};ListView_HitTest(h,&hit);ListView_SetItemState(h,-1,0,LVIS_DROPHILITED);if(hit.iItem>=0)ListView_SetItemState(h,hit.iItem,LVIS_DROPHILITED,LVIS_DROPHILITED);RECT r{};GetClientRect(h,&r);if(hit.pt.y<16)ListView_Scroll(h,0,-UiControlHeight());else if(hit.pt.y>r.bottom-16)ListView_Scroll(h,0,UiControlHeight());return 0;}
 if(m==WM_LBUTTONUP&&s->dragging>=0){int from=s->dragging;s->dragging=-1;LVHITTESTINFO hit{};hit.pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};ListView_HitTest(h,&hit);ListView_SetItemState(h,-1,0,LVIS_DROPHILITED);ReleaseCapture();try{MoveThumbnail(*s,from,hit.iItem);}catch(const std::exception& e){SetDlgItemTextW(s->h,Info,winrt::to_hstring(e.what()).c_str());}return 0;}
 if(m==WM_CAPTURECHANGED||(m==WM_KEYDOWN&&w==VK_ESCAPE&&s->dragging>=0)){s->dragging=-1;ListView_SetItemState(h,-1,0,LVIS_DROPHILITED);if(m==WM_KEYDOWN){ReleaseCapture();return 0;}}
 if(m==WM_NCDESTROY)RemoveWindowSubclass(h,GridInput,id);return DefSubclassProc(h,m,w,l);
}
void FinishManager(HWND h,UiState& s){if(s.embedded)DestroyWindow(h);else EndDialog(h,IDCANCEL);}
INT_PTR CALLBACK Dialog(HWND h,UINT m,WPARAM w,LPARAM l)try{auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));if(m==WM_INITDIALOG){s=reinterpret_cast<UiState*>(l);s->h=h;manager=h;SetWindowLongPtrW(h,DWLP_USER,l);Control(h,L"COMBOBOX",L"",CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL|WS_TABSTOP,Lists);Control(h,L"EDIT",L"新しいマイリスト",WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL,Name);Control(h,L"BUTTON",L"リスト ▼",WS_TABSTOP,Actions);Control(h,L"BUTTON",L"画像 ▼",WS_TABSTOP,ImageActions);Control(h,L"BUTTON",L"再生 ▼",WS_TABSTOP,PlayActions);Control(h,L"BUTTON",L"ZIP ▼",WS_TABSTOP,ZipActions);Control(h,L"BUTTON",L"容量設定",WS_TABSTOP,Settings);Control(h,L"BUTTON",L"名前を変更",WS_TABSTOP,RenameList);s->grid=std::make_unique<Grid>(h,Entries,s->store);SetWindowSubclass(s->grid->Window(),GridInput,513,reinterpret_cast<DWORD_PTR>(s));Control(h,L"EDIT",L"",ES_READONLY|ES_MULTILINE|ES_AUTOVSCROLL|WS_VSCROLL|WS_TABSTOP,ManagementInfo);Control(h,L"STATIC",L"画像を登録・選択してください。画像左クリック:次／右クリック:前",0,Info);Control(h,L"BUTTON",L"中止",WS_TABSTOP,Stop);EnableWindow(GetDlgItem(h,Stop),FALSE);if(s->embedded)Control(h,L"BUTTON",L"一覧に戻る",WS_TABSTOP,IDCANCEL);s->canvas=CreateWindowExW(0,L"KuniMyListCanvas",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|WS_TABSTOP,0,0,1,1,h,reinterpret_cast<HMENU>(Canvas),GetModuleHandleW(nullptr),s);if(!s->embedded)SetWindowPos(h,nullptr,0,0,1050,720,SWP_NOMOVE|SWP_NOZORDER);ApplyDialogTheme(h);Layout(h,*s);Refresh(*s);if(s->createSelected)BeginDraft(*s,s->selected);if(!s->store->PendingOperations().empty())SetDlgItemTextW(h,Info,L"未完了の復旧記録があります。［リスト］から確認できます。元データは保全しています。");Decoder(*s);if(s->initialAction)PostMessageW(h,WM_COMMAND,s->initialAction,0);SetTimer(h,1,16,nullptr);if(s->inspect)SetTimer(h,2,150,nullptr);return TRUE;}
 if(!s)return FALSE;if(m==WM_MOUSEWHEEL&&s->embedded&&app.shellPane&&!s->inspect){GuiShellWheel(GET_WHEEL_DELTA_WPARAM(w));return TRUE;}if(m==WM_GETMINMAXINFO){reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={500,360};return TRUE;}if(m==WM_SIZE){Layout(h,*s);return TRUE;}
 if(m==WM_TIMER){if(w==2){KillTimer(h,2);try{s->inspect(h);}catch(...){s->inspectionError=std::current_exception();FinishManager(h,*s);}return TRUE;}
  auto now=GetTickCount64();UpdatePlayback(*s,now);
  s->grid->Poll();if(now>=s->detailsDue){s->detailsDue=now+200;UpdateManagement(*s);auto status=ManagementStatus()+L" | "+stage3::MonitorStatus();if(s->embedded&&s->editing&&(!app.shellPane||app.shellCategory==2)&&Text(app.status)!=status)SetWindowTextW(app.status,status.c_str());}if(s->busy&&now-s->lastProgress>=500){s->lastProgress=now;auto text=L"処理中: "+std::to_wstring(s->progress.done.load()/1024)+L" KiB（中止できます）";SetDlgItemTextW(h,Info,text.c_str());}
  if(s->busy&&s->operation.wait_for(std::chrono::seconds(0))==std::future_status::ready){auto message=s->operation.get();s->busy=false;for(int id:std::array<int,7>{Lists,Name,RenameList,Actions,ImageActions,ZipActions,Settings})EnableWindow(GetDlgItem(h,id),TRUE);EnableWindow(GetDlgItem(h,Stop),FALSE);Refresh(*s);SetDlgItemTextW(h,Info,message.c_str());if(s->closing){FinishManager(h,*s);return TRUE;}if(message.size()>120&&!s->inspect)MessageBoxW(h,message.c_str(),L"マイリスト処理結果",MB_OK|MB_ICONINFORMATION);if(message.find(L"容量不足")!=message.npos&&!s->inspect)RepairMenu(*s);if(s->closing){FinishManager(h,*s);return TRUE;}}
  return TRUE;
 }
 if(m==WM_COMMAND&&LOWORD(w)==IDCANCEL&&s->embedded&&s->editing){ToggleEditing();return TRUE;}
 if(m==WM_CLOSE||(m==WM_COMMAND&&LOWORD(w)==IDCANCEL)){s->playing=false;++s->epoch;if(s->busy){s->closing=true;s->progress.Cancel();}else FinishManager(h,*s);return TRUE;}
 if(m==WM_NOTIFY&&reinterpret_cast<NMHDR*>(l)->idFrom==Entries){auto header=reinterpret_cast<NMHDR*>(l);
  if(header->code==NM_CUSTOMDRAW&&s->grid){SetWindowLongPtrW(h,DWLP_MSGRESULT,s->grid->Draw(reinterpret_cast<NMLVCUSTOMDRAW*>(l)));return TRUE;}
  if(header->code==LVN_BEGINDRAG&&!s->busy){if(ListView_GetSelectedCount(s->grid->Window())!=1){SetDlgItemTextW(h,Info,L"順序を変える画像を1枚選択してください。");return TRUE;}s->dragging=reinterpret_cast<NMLISTVIEW*>(l)->iItem;SetCapture(s->grid->Window());return TRUE;}
  if(header->code==LVN_GETINFOTIPW){auto tip=reinterpret_cast<NMLVGETINFOTIPW*>(l);if(tip->iItem>=0&&tip->iItem<int(s->items.size())){auto& item=s->items[tip->iItem];auto text=L"登録順: "+std::to_wstring(tip->iItem+1)+L"\r\n"+item.path+L"\r\n"+s->grid->State(tip->iItem);wcsncpy_s(tip->pszText,tip->cchTextMax,text.c_str(),_TRUNCATE);}return TRUE;}
  if(header->code==NM_DBLCLK){int at=reinterpret_cast<NMITEMACTIVATE*>(l)->iItem;if(at>=0&&at<int(s->items.size())&&!s->busy){ToggleSeparate(*s);Request(*s,s->items[at]);}return TRUE;}
 }
 if(m==WM_NOTIFY&&reinterpret_cast<NMHDR*>(l)->idFrom==Entries&&reinterpret_cast<NMHDR*>(l)->code==LVN_ITEMCHANGED){auto c=reinterpret_cast<NMLISTVIEW*>(l);if(c->iItem>=0&&c->iItem<int(s->items.size())&&(c->uNewState&LVIS_SELECTED)&&!(c->uOldState&LVIS_SELECTED)&&!s->refreshing&&!s->busy){s->playing=false;++s->epoch;s->next.reset();s->detailsDue=0;Request(*s,s->items[c->iItem]);}return TRUE;}
 if(m==WM_COMMAND){if(LOWORD(w)==Name)return FALSE;try{int id=LOWORD(w);if(id==Lists&&HIWORD(w)==CBN_SELCHANGE){auto at=SendDlgItemMessageW(h,Lists,CB_GETCURSEL,0,0);if(at>=0&&at<int(s->lists.size())){s->list=s->lists[size_t(at)].id;s->playing=false;++s->epoch;Refresh(*s);}}else if(id==Actions||id==ImageActions||id==PlayActions||id==ZipActions)Menu(h,*s,id);else Action(*s,id);}catch(const std::exception& e){SetDlgItemTextW(h,Info,winrt::to_hstring(e.what()).c_str());if(!s->inspect)MessageBoxW(h,winrt::to_hstring(e.what()).c_str(),L"マイリスト",MB_OK|MB_ICONINFORMATION);}return TRUE;}
 if(m==WM_NOTIFY){SetWindowLongPtrW(h,DWLP_MSGRESULT,ThemeNotify(reinterpret_cast<NMHDR*>(l)));return TRUE;}if(m==WM_DRAWITEM&&ThemeDrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(l)))return TRUE;if(m==WM_CTLCOLORSTATIC||m==WM_CTLCOLOREDIT||m==WM_CTLCOLORBTN)return ThemeControlColor(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));if(m==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);FillRect(reinterpret_cast<HDC>(w),&r,ThemeBrush());return TRUE;}return FALSE;
}catch(...){auto state=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));if(state){state->progress.Cancel();state->inspectionError=std::current_exception();FinishManager(h,*state);}return TRUE;}
}
void Show(HWND owner,const std::vector<std::wstring>& add,const std::function<void(HWND)>& inspect,bool createSelected,bool embeddedTest,bool browsing,int initialAction){if(manager){auto current=reinterpret_cast<UiState*>(GetWindowLongPtrW(manager,DWLP_USER));if(createSelected&&current){if(current->busy){Counts(L"マイリストの処理が終わってから作成してください。");return;}BeginDraft(*current,add);}GuiShellSelect(2);::Layout();SetForegroundWindow(manager);return;}if(!inspect)GuiShellSelect(2);UiState state;state.embedded=!inspect||embeddedTest;state.restoreListVisible=IsWindowVisible(app.list)!=FALSE;state.restoreSideVisible=IsWindowVisible(app.side)!=FALSE;state.editing=!browsing;state.initialAction=initialAction;state.list=viewedList;state.createSelected=createSelected;state.selected=add;state.inspect=inspect;state.store=std::make_shared<Store>(AppDirectory(),LoadConfig(AppDirectory()));activeStore=state.store;UpdateRamBudget(uint64_t(app.cacheMB)*1000000,app.imageBytes,app.memoryCache);RegisterCanvasClass();struct Template{DLGTEMPLATE d;WORD menu,cls;wchar_t title[16];}t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_CLIPCHILDREN|DS_MODALFRAME|DS_CENTER,0,0,0,0,500,350},0,0,L"マイリスト"};if(state.embedded){t.d.style=WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN|DS_CONTROL;auto panel=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&t.d,owner,Dialog,reinterpret_cast<LPARAM>(&state));winrt::check_bool(panel!=nullptr);::Layout();Counts();MSG msg{};while(IsWindow(panel)){auto result=GetMessageW(&msg,nullptr,0,0);if(result<=0){if(!result)PostQuitMessage(int(msg.wParam));DestroyWindow(panel);break;}if(GuiShellInput(msg)||BrowserInput(msg))continue;if(!IsDialogMessageW(panel,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}}}else DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.d,owner,Dialog,reinterpret_cast<LPARAM>(&state));manager=nullptr;UpdateWindowTitle();if(state.embedded){ShowWindow(app.list,state.restoreListVisible?SW_SHOW:SW_HIDE);ShowWindow(app.side,state.restoreSideVisible?SW_SHOW:SW_HIDE);::Layout();}Counts();state.progress.Cancel();state.StopDecoder();if(state.operation.valid()){state.progress.Cancel();state.operation.wait();}if(state.separate)DestroyWindow(state.separate);activeStore.reset();if(closeApplication){closeApplication=false;PostMessageW(app.window,WM_CLOSE,0,0);}if(state.inspectionError)std::rethrow_exception(state.inspectionError);}
bool DrawManagementGrid(NMHDR* hdr,LRESULT& result){if(!manager||!IsWindow(manager)||hdr->code!=NM_CUSTOMDRAW)return false;auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(manager,DWLP_USER));if(!s||!s->grid||hdr->hwndFrom!=s->grid->Window())return false;result=s->grid->Draw(reinterpret_cast<NMLVCUSTOMDRAW*>(hdr));return true;}
std::wstring ManagementStatus(){
 if(!manager||!IsWindow(manager)||(app.shellPane&&app.shellCategory!=2))return {};auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(manager,DWLP_USER));if(!s||!s->embedded||!s->editing)return {};
 return L"マイリスト登録: "+std::to_wstring(s->items.size())+L"画像 | 選択: "+std::to_wstring(ListView_GetSelectedCount(GetDlgItem(manager,Entries)))+L"画像 | "+Text(GetDlgItem(manager,Info));
}
void LayoutEmbedded(){if(!manager||(GetWindowLongPtrW(manager,GWL_STYLE)&WS_CHILD)==0)return;auto state=reinterpret_cast<UiState*>(GetWindowLongPtrW(manager,DWLP_USER));if(app.shellPane&&state){const bool visible=app.shellCategory==2;ShowWindow(manager,visible?SW_SHOWNA:SW_HIDE);ShowWindow(app.list,visible&&state->editing?SW_HIDE:SW_SHOWNA);if(!visible)return;RECT r{};GetClientRect(app.window,&r);SetWindowPos(manager,HWND_TOP,0,0,r.right,r.bottom,SWP_NOACTIVATE);Layout(manager,*state);ShowWindow(app.list,state->editing?SW_HIDE:SW_SHOWNA);return;}RECT r{};GetClientRect(app.list,&r);MapWindowPoints(app.list,app.window,reinterpret_cast<POINT*>(&r),2);RECT parent{};GetClientRect(app.window,&parent);SetWindowPos(manager,HWND_TOP,r.left,r.top,std::max(1L,parent.right-r.left-8),std::max(1L,r.bottom-r.top),SWP_NOACTIVATE);ShowWindow(app.list,SW_HIDE);ShowWindow(app.side,SW_HIDE);}
void UpdateWindowTitle(){
 if(!app.window)return;std::wstring title=L"KuniVRCPhotEditor v" KUNI_VERSION_TEXT;
 if(app.shellCategory==2){
  std::wstring name;
  if(manager&&IsWindow(manager)){auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(manager,DWLP_USER));if(s){auto row=std::find_if(s->lists.begin(),s->lists.end(),[&](auto& list){return list.id==s->list;});if(row!=s->lists.end())name=row->name;}}
  else if(viewedList)name=viewedName;
  if(!name.empty())title+=L" — マイリスト："+name;
 }
 if(Text(app.window)!=title)SetWindowTextW(app.window,title.c_str());
}
bool Active(){return manager&&IsWindow(manager);}
bool Editing(){if(!Active())return false;auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(manager,DWLP_USER));return s&&s->editing;}
void ToggleEditing(){
 if(!Active()){if(!GuardTransition([]{ToggleEditing();}))return;RememberDirectory();Show(app.window,SelectedFiles());return;}
 auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(manager,DWLP_USER));if(!s)return;
 if(s->busy){Counts(L"マイリストの処理が終わってから切り替えてください。");return;}
 if(!GuardTransition([]{ToggleEditing();}))return;
 auto chosen=Selection(*s);std::vector<std::wstring> picked;for(auto& item:chosen)picked.push_back(item.path);
 s->editing=!s->editing;s->dragging=-1;s->selected=SelectedFiles();
 if(s->editing){RememberDirectory();Refresh(*s);for(size_t i=0;i<s->items.size();++i)if(std::any_of(chosen.begin(),chosen.end(),[&](auto& item){return item.id==s->items[i].id;}))ListView_SetItemState(s->grid->Window(),int(i),LVIS_SELECTED,LVIS_SELECTED);}
 else{if(s->createSelected){s->createSelected=false;s->list=viewedList;SetDlgItemTextW(s->h,Actions,L"リスト ▼");for(int control:{Lists,ImageActions,PlayActions,ZipActions})EnableWindow(GetDlgItem(s->h,control),TRUE);Refresh(*s);}s->grid->Reset({});PublishList(*s,&picked);}
 ::Layout();Counts();
}
void CategoryAction(int id){
 const int commands[]{ImageActions,PlayActions,ZipActions,Settings};if(id<0||id>=4)return;
 if(Active()){SendMessageW(manager,WM_COMMAND,commands[id],0);return;}
 Show(app.window,SelectedFiles(),{},false,false,true,commands[id]);
}
bool LeaveForFiles(){
 if(!GuardTransition([]{GuiShellSelect(0);}))return false;
 if(Active()){
  auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(manager,DWLP_USER));
  if(s&&s->busy){Counts(L"マイリストの処理が終わってからファイルへ戻ってください。");return false;}
  SendMessageW(manager,WM_CLOSE,0,0);
 }
 if(app.mylistView){
  CancelSearch();ResetCategoryView();app.categoryMode=0;app.displayCategoryMode=0;app.mylistView=false;
  if(directoryView.valid&&SameFolderAddress(directoryView.folder,app.folder)){
   app.allFiles=directoryView.all;app.directories=directoryView.directories;app.folderItems={app.directories.begin(),app.directories.end()};app.appliedQuery=directoryView.query;app.restoreSelection=directoryView.selected;
   CommitDisplay(directoryView.files,directoryView.focused);SetWindowTextW(app.path,directoryView.folder.c_str());SetWindowTextW(app.searchEdit,directoryView.query.c_str());
   for(int i=0;i<int(app.files.size());++i)if(Same(app.files[i],directoryView.top)){ListView_EnsureVisible(app.list,i,FALSE);RECT r{};if(ListView_GetItemRect(app.list,i,&r,LVIR_BOUNDS))ListView_Scroll(app.list,0,r.top-directoryView.topY);break;}
  }else if(!app.folder.empty()){OpenFolder(app.folder,false,L"",false);}else{app.allFiles.clear();app.directories.clear();app.folderItems.clear();CommitDisplay({},L"");SetWindowTextW(app.path,L"");}
 }
 Counts();return true;
}
bool EnsureMemory(HWND owner,uint64_t required,const std::function<bool()>& decision,int minimumMB){
 if(!decision&&(app.suppressMemoryWarning||app.memoryWarningShown||!MemoryBudgetLow()))return false;
 const auto used=uint64_t(app.imageBytes)+ReservedRam();
 const auto target=used+required+16*MiB;
 const auto wanted=std::max<uint64_t>(minimumMB,std::max<uint64_t>(app.cacheMB+1,(target+999999)/1000000));
 const int proposed=int(std::min<uint64_t>(ThumbnailMemoryMaxMB,wanted));
 MEMORYSTATUSEX memory{sizeof(memory)};
 const bool canExpand=!app.settingsProtected&&proposed>app.cacheMB&&
     GlobalMemoryStatusEx(&memory)&&required<=memory.ullAvailPhys/2&&
     uint64_t(proposed-app.cacheMB)*1000000<=std::min(memory.ullAvailPhys,memory.ullAvailPageFile)&&
     (!required||target<=uint64_t(proposed)*1000000);
 if(decision){if(!canExpand||!decision())return false;}
 else{
  TASKDIALOG_BUTTON buttons[]{{IDYES,L"拡張する"},{IDNO,L"このまま"}};
  std::wstring detail=L"現在の上限は "+std::to_wstring(app.cacheMB)+L" MB です。";
  if(canExpand){detail+=L"\n拡張後の上限は "+std::to_wstring(proposed)+L" MB です（最大2147 MB）。";
   if(wanted>uint64_t(proposed))detail+=L"\n上限まで拡張しても、一部の画像を表示できない場合があります。";}
  else detail+=L"\n現在の条件ではメモリ上限を拡張できません。";
  TASKDIALOGCONFIG config{sizeof(config)};
  config.hwndParent=owner;config.pszWindowTitle=L"設定メモリ不足";
  config.pszMainInstruction=L"設定メモリの残量が10％以下です。";config.pszContent=detail.c_str();
  config.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION;
  if(canExpand){config.cButtons=2;config.pButtons=buttons;config.nDefaultButton=IDNO;}
  else config.dwCommonButtons=TDCBF_OK_BUTTON;
  int answer=IDNO;
  app.memoryWarningShown=true;
  if(FAILED(TaskDialogIndirect(&config,&answer,nullptr,nullptr))){app.memoryWarningShown=false;return false;}
  if(!canExpand||answer!=IDYES)return false;
 }
 ChangeCacheLimit(proposed);
 return app.cacheMB==proposed;
}
void ViewList(Id id){
 if(!GuardTransition([id]{ViewList(id);}))return;if(app.folderPending||app.saving||app.sorting||app.backupBusy||app.batchLoading)return;
 auto store=activeStore.lock();if(!store)store=std::make_shared<Store>(AppDirectory(),LoadConfig(AppDirectory()));auto rows=store->Items(id);auto lists=store->Lists();auto list=std::find_if(lists.begin(),lists.end(),[&](const List& row){return row.id==id;});Need(list!=lists.end(),"リストが見つかりません。");
 if(manager){auto state=reinterpret_cast<UiState*>(GetWindowLongPtrW(manager,DWLP_USER));if(state&&state->busy){Counts(L"マイリストの処理が終わってから切り替えてください。");return;}if(state&&!state->editing){RememberDirectory();viewedList=id;state->list=id;Refresh(*state);if(!app.mylistView)PublishList(*state);::Layout();Counts();return;}SendMessageW(manager,WM_CLOSE,0,0);}
 RememberDirectory();viewedList=id;viewedName=list->name;
 CancelSearch();ResetCategoryView();app.categoryMode=0;app.displayCategoryMode=0;app.mylistView=true;app.allFiles.clear();for(auto& row:rows)app.allFiles.push_back(row.path);app.restoreSelection.clear();CommitDisplay(app.allFiles,L"");SetWindowTextW(app.path,(L"マイリスト："+list->name).c_str());Counts(L"マイリスト："+list->name+L"（"+std::to_wstring(rows.size())+L"件）");UpdateWindowTitle();
}
void ToolbarMenu(HWND owner){auto menu=CreatePopupMenu(),listsMenu=CreatePopupMenu();auto lists=RegistrationLists();AppendMenuW(menu,MF_STRING,1,L"管理画面");for(size_t i=0;i<lists.size();++i){auto name=lists[i].name;size_t at=0;while((at=name.find(L'&',at))!=name.npos){name.insert(at,L"&");at+=2;}AppendMenuW(listsMenu,MF_STRING,1000+i,name.c_str());}if(lists.empty())AppendMenuW(listsMenu,MF_STRING|MF_GRAYED,0,L"作成済みのリストはありません");AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(listsMenu),L"リスト");RECT r{};GetWindowRect(AppControl(MyListsMenu),&r);auto action=TrackUiMenu(menu,TPM_RETURNCMD,r.left,r.bottom,owner,nullptr);DestroyMenu(menu);try{if(action==1){if(GuardTransition([owner]{Show(owner);}))Show(owner);}else if(action>=1000&&size_t(action-1000)<lists.size())ViewList(lists[size_t(action-1000)].id);}catch(const std::exception& e){MessageBoxW(owner,winrt::to_hstring(e.what()).c_str(),L"マイリスト",MB_OK|MB_ICONWARNING);}}
std::vector<List> RegistrationLists(){if(auto store=activeStore.lock())return store->Lists();return Store(AppDirectory(),LoadConfig(AppDirectory())).Lists();}
namespace {
struct Registration {
 std::shared_ptr<Store> store;Id list=0;std::vector<std::wstring> files;Progress progress;
 RegistrationStatus status;std::future<std::wstring> worker;std::wstring message;std::exception_ptr error;
 std::function<void(HWND)> inspect;
};
enum{RegistrationBar=5301,RegistrationFile};
void UpdateRegistration(HWND h,Registration& s){
 auto v=s.status.Read();auto done=v.caching?v.cacheDone:v.done,total=v.caching?v.cacheTotal:v.total;
 auto percent=total?std::min<size_t>(100,done*100/total):100;
 auto text=s.progress.cancel.load()?std::wstring(L"中止待ち（登録済みの項目は保持します）"):std::wstring(v.caching?L"自動キャッシュ中…":L"マイリストに登録中…");
 text+=L"  "+std::to_wstring(percent)+L"%\r\n処理済み "+std::to_wstring(done)+L" / "+std::to_wstring(total)+L"件\r\n登録 "+std::to_wstring(v.added)+L"件／重複スキップ "+std::to_wstring(v.duplicates)+L"件／失敗 "+std::to_wstring(v.failed)+L"件";
 if(v.caching)text+=L"\r\n画像登録は完了しています。";
 if(Text(GetDlgItem(h,Info))!=text)SetDlgItemTextW(h,Info,text.c_str());
 if(Text(GetDlgItem(h,RegistrationFile))!=v.file)SetDlgItemTextW(h,RegistrationFile,v.file.c_str());
 SendDlgItemMessageW(h,RegistrationBar,PBM_SETPOS,percent,0);
}
void LayoutRegistration(HWND h){
 RECT r{};GetClientRect(h,&r);int line=UiLineHeight()+6,bh=UiControlHeight(),width=std::max(1L,r.right-24);
 MoveWindow(GetDlgItem(h,Info),12,12,width,line*5,TRUE);
 int y=12+line*5;MoveWindow(GetDlgItem(h,RegistrationBar),12,y,width,20,TRUE);y+=28;
 MoveWindow(GetDlgItem(h,RegistrationFile),12,y,width,line,TRUE);
 MoveWindow(GetDlgItem(h,IDCANCEL),std::max(12L,r.right-112),r.bottom-bh-12,100,bh,TRUE);
}
INT_PTR CALLBACK RegistrationDialog(HWND h,UINT m,WPARAM w,LPARAM l){
 auto s=reinterpret_cast<Registration*>(GetWindowLongPtrW(h,DWLP_USER));
 try{
  if(m==WM_INITDIALOG){s=reinterpret_cast<Registration*>(l);registrationWindow=h;SetWindowLongPtrW(h,DWLP_USER,l);
   Control(h,L"STATIC",L"選択画像を登録しています…",SS_NOPREFIX,Info);
   auto bar=Control(h,PROGRESS_CLASSW,L"",0,RegistrationBar);Control(h,L"STATIC",L"",SS_ENDELLIPSIS|SS_NOPREFIX,RegistrationFile);
   Control(h,L"BUTTON",L"中止",WS_TABSTOP,IDCANCEL);ApplyDialogTheme(h);
   SetWindowTheme(bar,L"",L"");SendMessageW(bar,PBM_SETRANGE32,0,100);SendMessageW(bar,PBM_SETBKCOLOR,0,ThemeBackground());SendMessageW(bar,PBM_SETBARCOLOR,0,RGB(0,120,215));
   RECT r{};GetClientRect(h,&r);int height=(UiLineHeight()+6)*6+UiControlHeight()+76;RECT outer{0,0,std::max(480L,r.right),height};AdjustWindowRectEx(&outer,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(h,GWL_EXSTYLE)));SetWindowPos(h,nullptr,0,0,outer.right-outer.left,outer.bottom-outer.top,SWP_NOMOVE|SWP_NOZORDER);LayoutRegistration(h);
   s->status.Update([&](auto& v){v.total=s->files.size();});UpdateRegistration(h,*s);
   s->worker=std::async(std::launch::async,[s]{auto hr=RoInitialize(RO_INIT_MULTITHREADED);IoThread io(s->progress);try{winrt::check_hresult(hr);auto result=RegisterImages(s->store,s->list,s->files,s->progress,s->status);RoUninitialize();return result;}catch(...){if(SUCCEEDED(hr))RoUninitialize();throw;}});
   SetTimer(h,1,100,nullptr);if(s->inspect)SetTimer(h,2,1,nullptr);return TRUE;
  }
  if(!s)return FALSE;
  if(m==WM_TIMER&&w==2){KillTimer(h,2);s->inspect(h);return TRUE;}
  if(m==WM_SIZE){LayoutRegistration(h);return TRUE;}
  if(m==WM_TIMER&&w==1){UpdateRegistration(h,*s);if(s->worker.valid()&&s->worker.wait_for(std::chrono::seconds(0))==std::future_status::ready){s->message=s->worker.get();UpdateRegistration(h,*s);EndDialog(h,IDOK);}return TRUE;}
  if(m==WM_CLOSE||(m==WM_COMMAND&&LOWORD(w)==IDCANCEL)){s->progress.Cancel();EnableWindow(GetDlgItem(h,IDCANCEL),FALSE);SetDlgItemTextW(h,Info,L"中止待ち（登録済みの項目は保持します）");return TRUE;}
  if(m==WM_DRAWITEM&&ThemeDrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(l)))return TRUE;
  if(m==WM_CTLCOLORSTATIC||m==WM_CTLCOLOREDIT||m==WM_CTLCOLORBTN)return ThemeControlColor(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));
  if(m==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);FillRect(reinterpret_cast<HDC>(w),&r,ThemeBrush());return TRUE;}
 }catch(...){if(s){s->error=std::current_exception();s->progress.Cancel();}EndDialog(h,IDCANCEL);return TRUE;}return FALSE;
}
}
void RegisterSelected(HWND owner,Id list,const std::vector<std::wstring>& files,const std::function<void(HWND)>& inspect){
 Need(!files.empty(),"追加する画像を選択してください。");Registration state;state.store=activeStore.lock();if(!state.store)state.store=std::make_shared<Store>(AppDirectory(),LoadConfig(AppDirectory()));
 auto lists=state.store->Lists();Need(std::any_of(lists.begin(),lists.end(),[&](const List& row){return row.id==list;}),"登録先のマイリストが見つかりません。");state.list=list;state.files=files;state.inspect=inspect;
 struct Template{DLGTEMPLATE d;WORD menu,cls;wchar_t title[16];}t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER,0,0,0,0,300,82},0,0,L"マイリストに登録"};
 auto result=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.d,owner,RegistrationDialog,reinterpret_cast<LPARAM>(&state));registrationWindow=nullptr;if(result==-1)winrt::throw_last_error();
 state.progress.Cancel();if(state.worker.valid())state.worker.wait();
 if(state.error){if(inspect)std::rethrow_exception(state.error);try{std::rethrow_exception(state.error);}catch(const std::exception& e){state.message=winrt::to_hstring(e.what()).c_str();}catch(...){state.message=L"登録に失敗しました。登録済みの項目は保持します。";}}
 Counts(state.message);if(!inspect&&!closeApplication&&(state.error||state.message.find(L"\r\n")!=std::wstring::npos))MessageBoxW(owner,state.message.c_str(),L"マイリスト登録結果",MB_OK|MB_ICONINFORMATION);if(closeApplication){closeApplication=false;PostMessageW(app.window,WM_CLOSE,0,0);}
}
void TitleUiTest(std::ostream& report){
 auto check=[&](bool ok,const char* label){report<<(ok?"PASS: ":"FAIL: ")<<label<<std::endl;Need(ok,label);};
 const std::wstring base=L"KuniVRCPhotEditor v" KUNI_VERSION_TEXT;
 const std::wstring prefix=base+L" — マイリスト：",longName(200,L'長');
 Id first=0,second=0;{Store store(AppDirectory(),LoadConfig(AppDirectory()));first=store.Create(L"タイトル確認 "+Unique());second=store.Create(longName);}
 viewedList=0;viewedName.clear();GuiShellSelect(2);check(Text(app.window)==base,"no selected list uses standard window title");
 ViewList(first);check(Text(app.window).find(prefix)==0,"OFF selected list name is added to main window title");
 ViewList(second);check(Text(app.window)==prefix+longName,"long list name is passed in full to native title bar");
 GuiShellSelect(3);check(Text(app.window)==base,"other categories restore standard title");
 GuiShellSelect(2);check(Text(app.window)==prefix+longName,"returning to MyList restores selected list title");
 Show(app.window,{},[&](HWND h){
  auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));check(Editing()&&Text(app.window)==prefix+longName,"ON selected list uses the same title");
  SetDlgItemTextW(h,Name,L"変更後のリスト名");SendMessageW(h,WM_COMMAND,RenameList,0);check(Text(app.window)==prefix+L"変更後のリスト名","rename immediately updates main window title");
  BeginDraft(*s,{});check(Text(app.window)==base,"uncreated draft has no selected-list title");ToggleEditing();check(Text(app.window)==prefix+L"変更後のリスト名","OFF restores saved list name after draft cancellation");
  s->store->RemoveList(second);Refresh(*s);check(Text(app.window).find(L"変更後のリスト名")==std::wstring::npos,"deleting selected list removes its old name from title");
  EndEditing();
 },false,true);
 GuiShellSelect(0);check(Text(app.window)==base,"File category restores standard title");
 {Store store(AppDirectory(),LoadConfig(AppDirectory()));store.RemoveList(first);}
}
void CategoryUiTest(const fs::path& photo,std::ostream& report){
 auto check=[&](bool ok,const char* label){report<<(ok?"PASS: ":"FAIL: ")<<label<<std::endl;Need(ok,label);};
 GuiShellSelect(2);for(int id:{7023,7024,7025,7026})check(IsWindowVisible(GetDlgItem(app.shellPane,id))&&IsWindowEnabled(GetDlgItem(app.shellPane,id)),"OFF category exposes common action entry");
 Id id=0;{Store store(AppDirectory(),LoadConfig(AppDirectory()));id=store.Create(L"カテゴリ試験 "+Unique());Progress p;store.Add(id,{photo.wstring()},p);}
 auto folder=app.folder;auto files=app.files;auto selected=SelectedFiles();
 ViewList(id);check(app.mylistView&&app.files.size()==1,"saved-list browsing uses normal image list");GuiShellSelect(0);
 check(!app.mylistView&&app.folder==folder&&app.files==files&&SelectedFiles()==selected,"File category restores directory and image selection");
 GuiShellSelect(2);
 Show(app.window,{},[&](HWND h){
  auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));
  check(Editing()&&IsWindowVisible(GetDlgItem(h,RenameList)),"ON category exposes explicit rename action");
  SetDlgItemTextW(h,Name,L"名前変更確認");SendMessageW(h,WM_COMMAND,RenameList,0);
  auto lists=s->store->Lists();check(std::any_of(lists.begin(),lists.end(),[&](auto& row){return row.id==id&&row.name==L"名前変更確認";}),"rename action updates selected saved list");
  auto pixel=[&](){auto dc=CreateCompatibleDC(nullptr);auto screen=GetDC(nullptr);auto image=CreateCompatibleBitmap(screen,180,40);ReleaseDC(nullptr,screen);auto old=SelectObject(dc,image);DRAWITEMSTRUCT d{};d.CtlID=7020;d.CtlType=ODT_BUTTON;d.hwndItem=GetDlgItem(app.shellPane,7020);d.hDC=dc;d.rcItem={0,0,180,40};SendMessageW(app.shellPane,WM_DRAWITEM,7020,reinterpret_cast<LPARAM>(&d));auto color=GetPixel(dc,2,2);SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);return color;};
  for(bool night:{false,true}){app.darkTheme=night;ApplyTheme();::Layout();auto a=pixel();SendMessageW(app.shellPane,WM_TIMER,19,0);auto b=pixel();check((a==RGB(255,0,0)&&b==ThemeBackground())||(b==RGB(255,0,0)&&a==ThemeBackground()),"ON button alternates red and main UI theme background");}
  ToggleEditing();check(!Editing()&&IsWindowVisible(app.list)&&app.mylistView,"OFF keeps normal thumbnails visible");
  for(int control:{ImageActions,PlayActions,ZipActions,Settings})check(IsWindowVisible(GetDlgItem(h,control))&&IsWindowEnabled(GetDlgItem(h,control)),"OFF manager retains common action button");
  ListView_SetItemState(app.list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);check(Selection(*s).size()==1&&Selection(*s)[0].list==id,"OFF image actions use selection from normal list");
  SendMessageW(h,WM_COMMAND,Play,0);check(s->playing&&s->separate&&IsWindowVisible(s->separate),"OFF playback command opens existing image display window");
  ToggleEditing();GuiShellSelect(3);check(pixel()==ThemeBackground(),"leaving category suspends editing highlight");GuiShellSelect(2);
  app.shellCollapsed=true;::Layout();check(pixel()==ThemeBackground(),"collapsed category suspends editing highlight");app.shellCollapsed=false;::Layout();
  ToggleEditing();auto count=s->store->Lists().size();Show(app.window,{}, {},true);check(s->createSelected&&Editing(),"new-list entry reuses the active controller as an editable draft");ToggleEditing();check(!Editing()&&!s->createSelected&&s->store->Lists().size()==count,"leaving a draft restores OFF controls without creating an empty list");
  GuiShellSelect(0);check(!Active()&&!app.mylistView&&app.files==files,"File category closes management and restores directory");
 },false,true);
 {Store store(AppDirectory(),LoadConfig(AppDirectory()));store.RemoveList(id);}
}
void RegistrationUiTest(const fs::path& photo,std::ostream& report){
 auto check=[&](bool ok,const char* label){report<<(ok?"PASS: ":"FAIL: ")<<label<<std::endl;Need(ok,label);};
 auto store=std::make_shared<Store>(AppDirectory(),LoadConfig(AppDirectory()));activeStore=store;
 struct Reset{~Reset(){activeStore.reset();}}reset;
 auto config=store->Configuration();config.automatic=false;store->Configure(config);
 auto list=store->Create(L"登録進捗試験 "+Unique());
 for(bool dark:{false,true}){
  app.darkTheme=dark;ApplyTheme();
  RegisterSelected(app.window,list,{photo.wstring(),photo.wstring(),(photo.parent_path()/L"invalid.txt").wstring()},[&](HWND h){
   auto s=reinterpret_cast<Registration*>(GetWindowLongPtrW(h,DWLP_USER));
   check(GetDlgItem(h,RegistrationBar)&&GetDlgItem(h,RegistrationFile)&&IsWindowEnabled(GetDlgItem(h,IDCANCEL)),"registration dialog exposes progress, filename and cancellation in current theme");
   check(s->worker.wait_for(std::chrono::seconds(10))==std::future_status::ready,"synthetic registration completes within smoke-test deadline");
   UpdateRegistration(h,*s);auto v=s->status.Read();
   check(v.done==3&&v.total==3&&v.failed==1&&v.added==(dark?0:1)&&v.duplicates==(dark?2:1)&&SendDlgItemMessageW(h,RegistrationBar,PBM_GETPOS,0,0)==100,"registered, duplicate and failed files all advance progress to 100 percent");
  });
 }
 config.automatic=true;store->Configure(config);
 RegisterSelected(app.window,list,{photo.wstring()},[&](HWND h){
  auto s=reinterpret_cast<Registration*>(GetWindowLongPtrW(h,DWLP_USER));
  check(s->worker.wait_for(std::chrono::seconds(10))==std::future_status::ready,"automatic cache phase completes within smoke-test deadline");
  UpdateRegistration(h,*s);auto v=s->status.Read();check(v.caching&&v.done==1&&v.cacheDone==v.cacheTotal&&v.cacheTotal==1,"automatic cache progress is separate from registration file counts");
 });
 Progress cancelled;cancelled.Cancel();RegistrationStatus status;bool stopped=false;
 try{RegisterImages(store,list,{photo.wstring()},cancelled,status);}catch(...){stopped=true;}
 check(stopped&&status.Read().done==0&&store->Items(list).size()==1,"cancellation preserves registered entries and does not mark unprocessed files complete");
 store->RemoveList(list);
}
void CloseFolderSlideshow(WPARAM expected){
    if(expected&&(!folderPlayer||expected!=reinterpret_cast<WPARAM>(folderPlayer->separate)))return;
    auto player=std::move(folderPlayer);
    if(player&&player->separate)DestroyWindow(player->separate);
}
void FolderSlideshowSettings(HWND owner){
    bool accepted=false;auto value=EditPlayback(owner,LoadFolderPlayback(),true,&accepted);
    if(!accepted)return;
    JsonObject config;
    config.Insert(L"seconds",JsonValue::CreateNumberValue(value.seconds));
    config.Insert(L"effect",JsonValue::CreateNumberValue(value.effect));
    config.Insert(L"milliseconds",JsonValue::CreateNumberValue(value.milliseconds));
    config.Insert(L"fps",JsonValue::CreateNumberValue(value.fps));
    config.Insert(L"random",JsonValue::CreateBooleanValue(value.random));
    config.Insert(L"repeat",JsonValue::CreateBooleanValue(value.repeat));
    config.Insert(L"presentation",JsonValue::CreateBooleanValue(value.presentation));
    WriteSettingsSection(AppDirectory(),L"folderSlideshow",winrt::to_string(config.Stringify()),L"");
}
void StartFolderSlideshow(HWND owner,const std::vector<std::wstring>& files){
    Need(!files.empty(),"表示できる画像がありません。");
    auto player=std::make_unique<UiState>();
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
void EndEditing(){if(manager)SendMessageW(manager,WM_CLOSE,0,0);}
bool Close(){auto h=registrationWindow?registrationWindow:manager;if(!h)return true;closeApplication=true;SendMessageW(h,WM_CLOSE,0,0);return false;}
std::wstring CacheUsage(){try{auto c=LoadConfig(AppDirectory());uint64_t bytes=0;size_t count=0;auto path=AppDirectory()/L"Data"/L"MyLists"/L"cache";if(fs::exists(path)&&Plain(path))for(auto& e:fs::directory_iterator(path))if(e.is_regular_file()&&Plain(e.path())){bytes+=e.file_size();++count;}auto limit=c.mode==0?L"自動（最大4GiB）":c.mode==1?std::to_wstring(c.gib)+L"GiB":L"OFF（保存分は保持）";auto pending=path.parent_path()/L"stage";if(fs::exists(pending)&&Plain(pending))for(auto& e:fs::directory_iterator(pending))if(e.is_regular_file()&&Plain(e.path())&&e.path().extension()==L".tmp")bytes+=e.file_size();std::wostringstream out;out<<std::fixed<<std::setprecision(3)<<double(bytes)/MiB<<L" MiB / "<<limit<<L" / "<<count<<L"枚";return out.str();}catch(...){return L"マイリスト使用量の取得に失敗しました。";}}
void ShowCacheConfiguration(HWND h){auto c=LoadConfig(AppDirectory());Form f{L"マイリストキャッシュ設定",{{L"容量 0:自動（最大4GiB、空き1GiBを残す） 1:任意 2:オフ",std::to_wstring(c.mode)},{L"任意容量（1～1024GiB）",std::to_wstring(c.gib)},{L"VRAM使用目安（16～4096MiB、初期150MiB）",std::to_wstring(c.vramMiB)},{L"現在使用量 / 設定容量（表示のみ）",CacheUsage()}},{{L"登録時に自動キャッシュ（初期OFF、容量設定とは独立）",c.automatic}}};if(!EditForm(h,f))return;Config next;next.mode=ParseInt(f.fields[0].second,0,2);next.gib=ParseInt(f.fields[1].second,1,1024);next.vramMiB=ParseInt(f.fields[2].second,16,4096);next.automatic=f.checks[0].second;SaveConfig(AppDirectory(),next);if(auto store=activeStore.lock())store->Configure(next);if(c.mode!=2&&next.mode==2)MessageBoxW(h,L"保存済みのキャッシュは自動削除されません。参照切れの保存画像は引き続き利用できます。",L"マイリストキャッシュ",MB_OK|MB_ICONINFORMATION);}
int GalleryUiTest(){auto root=AppDirectory();std::ofstream report(root/L"mylist-gallery-result.txt");auto check=[&](bool ok,const char* message){Need(ok,message);report<<"PASS: "<<message<<std::endl;};
 try{
 auto wait=[&](const std::function<bool()>& done){auto until=GetTickCount64()+20000;while(!done()){Need(GetTickCount64()<until,"gallery smoke check timeout");MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}Sleep(10);}};
 report<<"STEP: fixtures"<<std::endl;auto photos=root/(L"gallery-"+Unique());Directory(photos);std::vector<std::wstring> files;auto samples=fs::path(L"E:/GPT_WORKS/kVRCpeテスト用/2611");if(fs::is_directory(samples))for(auto& e:fs::directory_iterator(samples))if(e.is_regular_file()&&ImageExtension(e.path())){auto path=photos/(L"VRChat_long_filename_for_grid_alignment_"+std::to_wstring(files.size()+1)+e.path().extension().wstring());fs::copy_file(e.path(),path);files.push_back(path.wstring());if(files.size()==3)break;}
 if(files.size()!=3){files.clear();auto source=root.parent_path().parent_path().parent_path()/L"Images"/L"KuniVRCPhotEditor_v0.6.6_UI.png";for(int i=0;i<3;++i){auto target=photos/(L"sample-"+std::to_wstring(i)+L".png");fs::copy_file(source,target);files.push_back(target.wstring());}}
 report<<"STEP: normal view"<<std::endl;app.layout=L"right";app.sideWidth=360;app.autoThumbnails=false;app.hideFileNames=false;app.darkTheme=false;app.fontPt=12;SetAppFont(L"",12,false);SetWindowPos(app.window,nullptr,0,0,1166,793,SWP_NOMOVE|SWP_NOZORDER);ShowWindow(app.window,SW_SHOWNOACTIVATE);GuiShellSelect(4);OpenFolder(photos.wstring());wait([&]{return !app.folderPending&&app.loaded>=3;});ListView_SetItemState(app.list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);wait([&]{return app.previewPixels.width>0;});
 GuiShellSelect(4);for(bool dark:{false,true})for(bool tile:{false,true}){app.darkTheme=dark;app.hideFileNames=tile;ApplyTheme();ApplyThumbnailSize(true);wait([&]{return app.loaded>=3;});CaptureV0412Ui(root/(std::wstring(L"mylist-reference-")+(tile?L"B-":L"A-")+(dark?L"dark.png":L"light.png")),app.window);}
 report<<"STEP: normal screenshots complete"<<std::endl;Id listId;{auto store=std::make_shared<Store>(root,LoadConfig(root));listId=store->Create(L"確認用マイリスト");Progress progress;store->Add(listId,files,progress);auto rows=store->Items(listId);store->CacheItem(rows[0].id,progress);}fs::rename(files[0],fs::path(files[0]+L".moved"));fs::rename(files[2],fs::path(files[2]+L".moved"));
 report<<"STEP: open management"<<std::endl;GuiShellSelect(2);Show(app.window,{},[&](HWND h){report<<"STEP: management opened"<<std::endl;auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));s->list=listId;Refresh(*s);ListView_SetItemState(GetDlgItem(h,Entries),0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
  wait([&]{return s->grid->ReadyAt(0)&&s->grid->ReadyAt(1)&&s->grid->State(2).find(L"参照切れ")!=std::wstring::npos&&s->current&&!s->current->pixels.data.empty();});
  check((GetWindowLongPtrW(GetDlgItem(h,Entries),GWL_STYLE)&LVS_TYPEMASK)==LVS_ICON,"manager reuses viewer icon ListView and thumbnail rendering");check(IsWindowVisible(s->canvas)&&!s->separate,"selection previews inline on right without opening slideshow");check(s->current->source.cached&&s->current->source.message.find(L"参照切れ")!=std::wstring::npos,"missing original displays verified cache with reference warning");
  check(ManagementStatus().find(L"3画像 | 選択: 1画像")!=std::wstring::npos,"existing bottom status shows registrations and selection");
  for(bool dark:{false,true})for(bool tile:{false,true}){app.darkTheme=dark;app.hideFileNames=tile;ApplyTheme();ApplyThumbnailSize(true);ApplyDialogTheme(h);s->grid->Appearance();wait([&]{return s->grid->ReadyAt(0)&&s->grid->ReadyAt(1);});UpdateManagement(*s);
   auto grid=s->grid->Window();check(ListView_GetItemSpacing(grid,FALSE)==ListView_GetItemSpacing(app.list,FALSE),"management and normal grid use identical A/B cell spacing");check(bool(ListView_GetExtendedListViewStyle(grid)&LVS_EX_HIDELABELS)==tile,"B hides filenames without extra status rows");
   if(!tile){wchar_t label[512]{};ListView_GetItemText(grid,0,0,label,512);auto dc=GetDC(grid);auto old=SelectObject(dc,UiFont());SIZE size{};GetTextExtentPoint32W(dc,label,int(wcslen(label)),&size);SelectObject(dc,old);ReleaseDC(grid,dc);check(size.cx<=app.activeThumbnailWidth,"long filename fits the common thumbnail width");}
   check(ListView_GetSelectedCount(grid)==1,"appearance changes preserve selection");CaptureV0412Ui(root/(std::wstring(L"mylist-gallery-")+(tile?L"B-":L"A-")+(dark?L"dark.png":L"light.png")),app.window);}
  auto width=app.activeThumbnailWidth;app.autoThumbnails=true;SendMessageW(s->grid->Window(),WM_MOUSEWHEEL,MAKEWPARAM(MK_CONTROL,WHEEL_DELTA),0);wait([&]{return app.activeThumbnailWidth!=width&&s->grid->ReadyAt(0);});check(!app.autoThumbnails&&ListView_GetSelectedCount(s->grid->Window())==1,"management Ctrl+wheel resizes through common settings and keeps selection");
  SendMessageW(s->grid->Window(),WM_MOUSEWHEEL,MAKEWPARAM(MK_CONTROL,WORD(-WHEEL_DELTA)),0);wait([&]{return app.activeThumbnailWidth==width&&s->grid->ReadyAt(0)&&s->grid->ReadyAt(1);});
  auto original=s->items[0].id;RECT target{};ListView_GetItemRect(GetDlgItem(h,Entries),1,&target,LVIR_ICON);NMLISTVIEW begin{};begin.hdr={GetDlgItem(h,Entries),Entries,LVN_BEGINDRAG};begin.iItem=0;SendMessageW(h,WM_NOTIFY,Entries,reinterpret_cast<LPARAM>(&begin));SendMessageW(GetDlgItem(h,Entries),WM_LBUTTONUP,0,MAKELPARAM((target.left+target.right)/2,(target.top+target.bottom)/2));
  check(s->items[1].id==original&&s->store->Items(listId)[1].id==original,"thumbnail drag persists insertion order");check(ReservedRam()+app.imageBytes<=uint64_t(app.cacheMB)*1000000,"gallery image storage and pixels stay within shared image budget");SendMessageW(h,WM_COMMAND,Detach,0);check(s->separate&&IsWindowVisible(s->separate),"existing separate image window remains available");SendMessageW(s->separate,WM_CLOSE,0,0);check(IsWindowVisible(s->canvas)&&!IsWindowVisible(s->separate),"closing separate image restores inline preview");SendMessageW(h,WM_COMMAND,IDCANCEL,0);
 },false,true);
 check(!manager&&IsWindowEnabled(app.window),"upper return button closes management");report<<"ALL PASSED"<<std::endl;return 0;
 }catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;return 1;}
}
int UiTest(){auto root=AppDirectory();std::ofstream report(root/L"mylist-ui-result.txt");auto check=[&](bool ok,const char* message){Need(ok,message);report<<"PASS: "<<message<<std::endl;};try{
 auto photos=root/(L"mylist-ui-"+Unique());Directory(photos);auto repo=root.parent_path().parent_path().parent_path();auto a=photos/L"写真.png",b=photos/L"二枚目.png";fs::copy_file(repo/L"Images"/L"KuniVRCPhotEditor_v0.6.6_UI.png",a);fs::copy_file(a,b);SaveConfig(root,{});
 Show(app.window,{a.wstring(),b.wstring()},[&](HWND h){auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));auto wait=[&](const std::function<bool()>& done){auto until=GetTickCount64()+30000;while(!done()){Need(GetTickCount64()<until,"mylist UI timeout");MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}Sleep(5);}};
  check(GetDlgItem(h,Entries)&&GetDlgItem(h,Actions)&&GetDlgItem(h,PlayActions),"manager exposes list, image and playback actions");SetDlgItemTextW(h,Name,L"UI試験");SendMessageW(h,WM_COMMAND,NewList,0);check(s->list!=0,"UI creates a list");SendMessageW(h,WM_COMMAND,AddSelected,0);wait([&]{return !s->busy;});check(s->items.size()==2,"selected images register through asynchronous UI action");SendMessageW(h,WM_COMMAND,CacheImages,0);wait([&]{return !s->busy;});check(!s->store->Items(s->list)[0].sha.empty(),"UI caches selected list originals");
  s->playback.presentation=true;s->playback.effect=1;SendMessageW(h,WM_COMMAND,Play,0);wait([&]{return bool(s->current);});check(s->current->error.empty()&&!s->current->pixels.data.empty(),"slideshow asynchronously decodes image within shared RAM budget");auto id=s->current->item.id;SendMessageW(s->canvas,WM_LBUTTONUP,0,0);wait([&]{return s->current&&s->current->item.id!=id;});check(s->at==1,"presentation advances by image click");SendMessageW(h,WM_COMMAND,Detach,0);check(IsWindow(s->separate)&&!IsWindowVisible(s->canvas),"display detaches into separate window");SendMessageW(h,WM_COMMAND,FullScreen,0);check(s->fullscreen,"separate display enters full screen");SendMessageW(h,WM_COMMAND,FullScreen,0);SendMessageW(h,WM_COMMAND,Detach,0);check(!s->separate&&IsWindowVisible(s->canvas),"display returns from separate window");
  for(bool dark:{false,true}){app.darkTheme=dark;ApplyTheme();ApplyDialogTheme(h);SetWindowPos(h,nullptr,0,0,700,480,SWP_NOMOVE|SWP_NOZORDER);CaptureV0412Ui(root/(dark?L"mylist-dark.png":L"mylist-light.png"),h);}SetWindowPos(h,nullptr,0,0,500,360,SWP_NOMOVE|SWP_NOZORDER);RECT client{},button{};GetClientRect(h,&client);GetWindowRect(GetDlgItem(h,Stop),&button);MapWindowPoints(nullptr,h,reinterpret_cast<POINT*>(&button),2);check(button.top>=0&&button.bottom<=client.bottom,"minimum manager keeps footer accessible");SendMessageW(h,WM_CLOSE,0,0);
 });check(ReservedRam()==0,"closing joins decoder and releases image RAM");
 auto store=std::make_shared<Store>(root,LoadConfig(root));auto rows=store->Items(store->Lists().back().id);rows.resize(1);bool bulk=EditBulk(app.window,store,rows,[&](HWND h){auto wait=[&](const std::function<bool()>& done){auto until=GetTickCount64()+30000;while(!done()){Need(GetTickCount64()<until,"bulk UI timeout");MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}Sleep(5);}};check(ListView_GetItemCount(GetDlgItem(h,6501))==1,"bulk table shows selected registration");SetDlgItemTextW(h,6502,(photos/L"missing.png").c_str());SendMessageW(h,WM_COMMAND,IDOK,0);wait([&]{return IsWindowEnabled(GetDlgItem(h,IDOK));});wchar_t text[1024]{};ListView_GetItemText(GetDlgItem(h,6501),0,3,text,ARRAYSIZE(text));check(std::wstring(text).find(L"参照できないアドレスです")!=std::wstring::npos&&IsWindow(h),"invalid address remains uncommitted in bulk table");SetDlgItemTextW(h,6502,b.c_str());SendMessageW(h,WM_COMMAND,IDOK,0);wait([&]{return !IsWindow(h)||IsWindowEnabled(GetDlgItem(h,IDOK));});if(Text(GetDlgItem(h,6505))!=L"一括指定を確定しました。")throw std::runtime_error(winrt::to_string(Text(GetDlgItem(h,6505))));});check(bulk&&store->Get(rows[0].id).path==b.wstring(),"valid bulk address is committed after image validation");store.reset();
 // Exercise the production child-panel path with the parent still enabled.
 auto memoryBefore=app.cacheMB;check(!EnsureMemory(app.window,32*MiB,[]{return false;})&&app.cacheMB==memoryBefore,"declining memory increase preserves setting");
 app.cacheMB=16;UpdateRamBudget(16000000,app.imageBytes,app.memoryCache);check(EnsureMemory(app.window,64*MiB,[]{return true;})&&app.cacheMB>=80,"approving memory increase computes and saves required budget");{std::ifstream input(app.settings,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(input)),{});check(ParseViewerSettings(bytes).cacheMB==app.cacheMB,"approved memory allocation persists in settings");}app.cacheMB=memoryBefore;SaveSettings();UpdateRamBudget(uint64_t(app.cacheMB)*1000000,app.imageBytes,app.memoryCache);
 Show(app.window,{},[&](HWND h){auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));check(GetParent(h)==app.window&&(GetWindowLongPtrW(h,GWL_STYLE)&WS_CHILD)&&IsWindowEnabled(app.window),"management is embedded in enabled parent window");LayoutEmbedded();check(IsWindowVisible(s->canvas)&&GetDlgItem(h,IDCANCEL),"embedded manager offers right preview and upper return button");
  auto checkToolbar=[&]{RECT client{},list{},back{},actions{};GetClientRect(h,&client);auto bounds=[&](int id,RECT& r){GetWindowRect(GetDlgItem(h,id),&r);MapWindowPoints(nullptr,h,reinterpret_cast<POINT*>(&r),2);};bounds(Entries,list);bounds(IDCANCEL,back);bounds(Actions,actions);check(back.top==actions.top&&back.left<actions.left&&back.bottom<=list.top,"return button is first in upper action row above image list");const int toolbar[]{IDCANCEL,Actions,ImageActions,PlayActions,ZipActions,Settings};for(int id:toolbar){RECT r{};bounds(id,r);check(r.left>=0&&r.right<=client.right&&r.top>=0&&r.bottom<=list.top,"wrapped toolbar remains inside panel above list");}};
  checkToolbar();for(bool dark:{false,true}){app.darkTheme=dark;ApplyTheme();ApplyDialogTheme(h);SetWindowPos(h,nullptr,0,0,500,320,SWP_NOMOVE|SWP_NOZORDER);checkToolbar();CaptureV0412Ui(root/(dark?L"mylist-return-top-dark.png":L"mylist-return-top-light.png"),h);}LayoutEmbedded();
  SetDlgItemTextW(h,Name,L"親画面試験");SendMessageW(h,WM_COMMAND,NewList,0);Progress p;s->store->Add(s->list,{a.wstring(),b.wstring()},p);Refresh(*s);ListView_SetItemState(GetDlgItem(h,Entries),0,LVIS_SELECTED,LVIS_SELECTED);SendMessageW(h,WM_COMMAND,Detach,0);check(IsWindow(s->separate)&&(GetWindowLongPtrW(s->separate,GWL_STYLE)&WS_CHILD)==0&&GetWindow(s->separate,GW_OWNER)==app.window,"only image display is a separate top-level window");CaptureV0412Ui(root/L"mylist-parent-panel.png",app.window);SendMessageW(s->separate,WM_CLOSE,0,0);check(IsWindow(h)&&!IsWindowVisible(s->separate),"closing image display preserves parent management");SendMessageW(h,WM_COMMAND,IDCANCEL,0);},false,true);
 check(!manager&&IsWindow(app.window)&&IsWindowEnabled(app.window),"return action closes manager and restores usable parent view");
 {auto rows=RegistrationLists();ViewList(rows.back().id);check(app.mylistView&&app.files.size()==2&&!IsFolderItem(0),"saved list displays thumbnails in parent without folder entries");CaptureV0412Ui(root/L"mylist-parent-thumbnails.png",app.window);}
 // Copy representative supplied photos into isolated fixtures; never modify the originals.
 {auto samples=fs::path(L"E:/GPT_WORKS/kVRCpeテスト用/2611");if(fs::is_directory(samples)){std::vector<std::wstring> files;for(auto& e:fs::directory_iterator(samples)){if(e.is_regular_file()&&ImageExtension(e.path())){auto target=photos/(L"提供データ-"+std::to_wstring(files.size())+e.path().extension().wstring());fs::copy_file(e.path(),target);files.push_back(target.wstring());if(files.size()==3)break;}}if(!files.empty()){Id id;{Store store(root,LoadConfig(root));id=store.Create(L"提供データ表示試験");Progress p;store.Add(id,files,p);}ViewList(id);auto until=GetTickCount64()+30000;while(app.loaded<int(files.size())){Need(GetTickCount64()<until,"supplied photo thumbnail timeout");MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}Sleep(5);}check(app.files==files&&app.loaded==int(files.size()),"supplied test photos display as parent-window list thumbnails");CaptureV0412Ui(root/L"mylist-supplied-thumbnails.png",app.window);}}}
 // Context registration bypasses the manager and uses the same duplicate/cache rules.
 Id direct=0;{auto store=std::make_shared<Store>(root,LoadConfig(root));direct=store->Create(L"直接登録 & 試験");}
 RegisterSelected(app.window,direct,{a.wstring(),b.wstring()},[&](HWND h){check(GetDlgItem(h,IDCANCEL)!=nullptr,"direct registration has cancellable progress without manager");});
 RegisterSelected(app.window,direct,{a.wstring()});
 {Store store(root,LoadConfig(root));check(store.Items(direct).size()==2,"direct registration adds multiple images once and skips duplicate paths");}
 size_t listCount=RegistrationLists().size();
 Show(app.window,{a.wstring(),b.wstring()},[&](HWND h){auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));check(s->list==0&&s->items.empty()&&!IsWindowEnabled(GetDlgItem(h,Lists)),"new-list context opens an uncommitted draft instead of an existing list");SendMessageW(h,WM_CLOSE,0,0);},true);
 check(RegistrationLists().size()==listCount,"closing new-list draft does not create an empty list");
 Show(app.window,{a.wstring(),b.wstring()},[&](HWND h){auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));SetDlgItemTextW(h,Name,L"右クリックから新規登録");SendMessageW(h,WM_COMMAND,Actions,0);auto until=GetTickCount64()+30000;while(s->busy){Need(GetTickCount64()<until,"create and register UI timeout");MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}Sleep(5);}check(!s->createSelected&&s->items.size()==2&&Text(GetDlgItem(h,Name))==L"右クリックから新規登録","create-and-register button creates named list and registers original selection");SendMessageW(h,WM_CLOSE,0,0);},true);
 check(RegistrationLists().size()==listCount+1,"new-list registration creates exactly one list");
 ShowCacheSettings(4,[&](HWND h){check(GetDlgItem(h,2414)&&GetDlgItem(h,2460)&&IsWindowVisible(GetDlgItem(h,2464)),"integrated cache dialog exposes independent mylist capacity and automatic toggle");CaptureV0412Ui(root/L"mylist-cache-settings.png",h);});
 report<<"ALL PASSED"<<std::endl;return 0;
 }catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;return 1;}}

}
