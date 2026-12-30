#include "ViewerRuntime.h"
#include "TestOcr.h"
#include "WindowCapture.h"
#include "NativeTileOcr.h"
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <cwctype>
#include <set>
namespace test_ocr {
namespace {
std::mutex guard;std::condition_variable signal;std::thread thread;
bool stopping=true,active=false;std::shared_ptr<Pixels> pending,preview;std::wstring raw,status=L"テスト停止";
uint64_t generation=0;std::vector<ULONGLONG> imageStarts;
void Notify(){if(app.window)PostMessageW(app.window,WM_APP+4,0,0);}
std::wstring Trim(std::wstring text){while(!text.empty()&&iswspace(text.back()))text.pop_back();auto i=text.find_first_not_of(L" \t\r\n");return i==text.npos?L"":text.substr(i);}
void Receive(Pixels&& p,uint64_t version){std::lock_guard<std::mutex> lock(guard);if(stopping||version!=generation)return;pending=std::make_shared<Pixels>(std::move(p));preview=pending;signal.notify_all();Notify();}
Pixels ReadImage(const std::wstring& path){
    if(_wcsicmp(fs::path(path).extension().c_str(),L".webp")==0){auto info=ReadWebP(path,0,0);if(uint64_t(info.sourceWidth)*info.sourceHeight>16*1024*1024)throw std::runtime_error("Test OCR image limit: 16Mi pixels");bool high=person_ocr::GetSettings().highPrecision;auto p=ReadWebP(path,high?info.sourceWidth:4096,high?info.sourceHeight:4096);return {p.width,p.height,std::move(p.pixels),std::move(p.ram)};}
    ComPtr<IWICImagingFactory> factory;winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));ComPtr<IWICBitmapDecoder> decoder;winrt::check_hresult(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&decoder));ComPtr<IWICBitmapFrameDecode> frame;winrt::check_hresult(decoder->GetFrame(0,&frame));UINT w{},h{};frame->GetSize(&w,&h);if(uint64_t(w)*h>16*1024*1024)throw std::runtime_error("Test OCR image limit: 16Mi pixels");return Decode(factory.Get(),frame.Get(),w,h);
}
std::wstring Recognize(const Pixels& p,uint64_t version){
    if(person_ocr::GetSettings().highPrecision){std::vector<BYTE> gray(size_t(p.width)*p.height);for(size_t i=0;i<gray.size();++i){auto q=p.data.data()+i*4;gray[i]=BYTE((q[2]*77+q[1]*150+q[0]*29)>>8);}auto lines=person_ocr::RecognizeNativeTiles(p.width,p.height,gray,[&]{std::lock_guard<std::mutex> lock(guard);return stopping||version!=generation;});std::wstring text;std::set<std::wstring> unique;for(auto& line:lines)if(line.original&&unique.insert(line.text).second&&text.size()<60000)text+=line.text+L"\r\n";return text.substr(0,60000);}
    using namespace winrt::Windows;std::vector<Media::Ocr::OcrEngine> engines;
    for(auto lang:{L"ja",L"en"}){auto e=Media::Ocr::OcrEngine::TryCreateFromLanguage(Globalization::Language(lang));if(e)engines.push_back(e);}
    if(engines.empty()){auto e=Media::Ocr::OcrEngine::TryCreateFromUserProfileLanguages();if(e)engines.push_back(e);}
    if(engines.empty())throw std::runtime_error("Windows OCR language model unavailable");
    // Overlapping native-resolution tiles preserve small characters; two passes tolerate backgrounds.
    std::set<std::wstring> unique;std::wstring text;
    constexpr UINT tile=768,step=704;
    for(UINT y=0;y<p.height;y+=step)for(UINT x=0;x<p.width;x+=step){
        {std::lock_guard<std::mutex> lock(guard);if(stopping||version!=generation)return {};}
        UINT w=std::min(tile,p.width-x),h=std::min(tile,p.height-y);std::vector<BYTE> gray(size_t(w)*h);
        for(UINT j=0;j<h;++j)for(UINT i=0;i<w;++i){auto q=&p.data[(size_t(y+j)*p.width+x+i)*4];gray[size_t(j)*w+i]=BYTE((q[2]*77+q[1]*150+q[0]*29)>>8);}
        for(int pass=0;pass<2;++pass){
            std::vector<BYTE> scaled(size_t(w)*h*4);
            for(UINT j=0;j<h*2;++j)for(UINT i=0;i<w*2;++i){int v=gray[size_t(j/2)*w+i/2];if(pass){int sum=0,count=0;for(int dy=-2;dy<=2;++dy)for(int dx=-2;dx<=2;++dx){int a=int(i/2)+dx,b=int(j/2)+dy;if(a>=0&&b>=0&&a<int(w)&&b<int(h)){sum+=gray[size_t(b)*w+a];++count;}}v=v>=sum/count?255:0;}scaled[size_t(j)*w*2+i]=BYTE(v);}
            Storage::Streams::DataWriter writer;writer.WriteBytes(scaled);auto bitmap=Graphics::Imaging::SoftwareBitmap::CreateCopyFromBuffer(writer.DetachBuffer(),Graphics::Imaging::BitmapPixelFormat::Gray8,w*2,h*2);
            for(auto& e:engines){{std::lock_guard<std::mutex> lock(guard);if(stopping||version!=generation)return {};}auto result=e.RecognizeAsync(bitmap).get();for(auto line:result.Lines()){auto value=std::wstring(line.Text().c_str());if(unique.insert(value).second&&text.size()<60000)text+=value+L"\r\n";}}
            bitmap.Close();
        }
    }return text.substr(0,60000);
}
void Work(HWND target,int fps,int seconds,std::wstring path,uint64_t version,bool continuous=false){
    auto initialized=RoInitialize(RO_INIT_MULTITHREADED);std::unique_ptr<WindowCapture> capture;
    try{winrt::check_hresult(initialized);
        std::shared_ptr<Pixels> cached;
        if(!path.empty()){Receive(ReadImage(path),version);std::lock_guard<std::mutex> lock(guard);cached=preview;}
        else capture=std::make_unique<WindowCapture>(target,fps,1,[version](Pixels&& p,stage3::Time){Receive(std::move(p),version);},true,person_ocr::GetSettings().highPrecision);
        for(;;){std::shared_ptr<Pixels> image;{std::unique_lock<std::mutex> lock(guard);signal.wait_for(lock,std::chrono::milliseconds(100),[]{return stopping||pending;});if(stopping)break;image=std::move(pending);if(image)status=L"テストOCR処理中（保存なし）";}
            if(capture){auto error=capture->Error();if(!error.empty()||!IsWindow(target)||IsIconic(target)){std::lock_guard<std::mutex> lock(guard);status=error.empty()?L"対象ウィンドウ待ち／最小化":error;preview.reset();pending.reset();Notify();}}
            if(!image)continue;auto startedAt=std::chrono::steady_clock::now();if(!path.empty()){std::lock_guard<std::mutex> lock(guard);if(stopping||version!=generation)break;imageStarts.push_back(GetTickCount64());if(imageStarts.size()>8)imageStarts.erase(imageStarts.begin());}Notify();auto result=Recognize(*image,version);{std::lock_guard<std::mutex> lock(guard);if(!stopping&&version==generation){raw=std::move(result);status=L"テストOCR完了（推測・保存なし）";Notify();}}
            if(!path.empty()){if(!continuous)break;std::unique_lock<std::mutex> lock(guard);signal.wait_until(lock,startedAt+std::chrono::seconds(1),[&]{return stopping||version!=generation;});if(stopping||version!=generation)break;pending=cached;}
        }
    }catch(const winrt::hresult_error& e){std::lock_guard<std::mutex> lock(guard);status=L"テストOCR失敗: "+std::wstring(e.message().c_str());Notify();}
    catch(const std::exception& e){std::lock_guard<std::mutex> lock(guard);status=L"テストOCR失敗: "+std::wstring(winrt::to_hstring(e.what()).c_str());Notify();}
    capture.reset();{std::lock_guard<std::mutex> lock(guard);if(version==generation)active=false;}if(SUCCEEDED(initialized))RoUninitialize();
}
}
Pixels ReadImagePixels(const std::wstring& path){return ReadImage(path);}
bool NameLike(const std::wstring& value){
    auto text=Trim(value);if(text.empty())return false;
    int n=NormalizeString(NormalizationKC,text.c_str(),int(text.size()),nullptr,0);if(n<=0)return false;std::wstring normalized(n,L'\0');n=NormalizeString(NormalizationKC,text.c_str(),int(text.size()),normalized.data(),n);if(n<=0)return false;normalized.resize(n);
    int count=0;bool numeric=true,letter=false,joined=false;
    for(size_t i=0;i<normalized.size();++i){wchar_t c=normalized[i];WORD kind{},extra{};GetStringTypeW(CT_CTYPE1,&c,1,&kind);GetStringTypeW(CT_CTYPE3,&c,1,&extra);
        if(c==0x200D){joined=true;continue;}if(((extra&C3_NONSPACING)&&!(kind&C1_ALPHA))||c==0xFE0F)continue;
        if(!joined)++count;joined=false;
        if(c>=0xD800&&c<=0xDBFF&&i+1<normalized.size()&&normalized[i+1]>=0xDC00&&normalized[i+1]<=0xDFFF){++i;numeric=false;continue;}
        if(!(kind&C1_DIGIT)&&!iswspace(c))numeric=false;if(kind&C1_ALPHA)letter=true;
    }return count>=2&&count<20&&!numeric&&letter;
}
std::wstring FilterNames(const std::wstring& value){std::wistringstream stream(value);std::wstring line,out;std::set<std::wstring> unique;while(std::getline(stream,line)){line=Trim(line);if(NameLike(line)&&unique.insert(line).second)out+=line+L"\r\n";}return out;}
std::vector<person_ocr::Window> Windows(){std::vector<person_ocr::Window> list;EnumWindows([](HWND h,LPARAM data)->BOOL{DWORD pid{};GetWindowThreadProcessId(h,&pid);if(pid==GetCurrentProcessId()||!IsWindowVisible(h)||GetWindow(h,GW_OWNER))return TRUE;wchar_t title[1024]{};if(!GetWindowTextW(h,title,1024))return TRUE;reinterpret_cast<std::vector<person_ocr::Window>*>(data)->push_back({h,pid,title});return TRUE;},reinterpret_cast<LPARAM>(&list));return list;}
void Stop(){ {std::lock_guard<std::mutex> lock(guard);stopping=true;++generation;}signal.notify_all();if(thread.joinable())thread.join();std::lock_guard<std::mutex> lock(guard);active=false;pending.reset();preview.reset();raw.clear();status=L"テスト停止";}
void Capture(HWND target,int fps,int seconds){Stop();if(!target)return;std::lock_guard<std::mutex> lock(guard);stopping=false;active=true;auto version=++generation;status=L"テストキャプチャ開始";thread=std::thread(Work,target,fps,seconds,L"",version,false);}
void Image(const std::wstring& path,bool continuous){Stop();if(path.empty())return;std::lock_guard<std::mutex> lock(guard);stopping=false;active=true;auto version=++generation;status=L"画像OCR開始（1FPS固定）";imageStarts.clear();thread=std::thread(Work,nullptr,1,1,path,version,continuous);}
void PauseImage(){{std::lock_guard<std::mutex> lock(guard);stopping=true;++generation;active=false;pending.reset();status=L"画像認識：停止（1FPS固定）";}signal.notify_all();Notify();}
bool Active(){std::lock_guard<std::mutex> lock(guard);return active;}
std::wstring Raw(){std::lock_guard<std::mutex> lock(guard);return raw;}
std::wstring Status(){std::lock_guard<std::mutex> lock(guard);return status;}
std::shared_ptr<const Pixels> Preview(){std::lock_guard<std::mutex> lock(guard);return preview;}
#ifdef KUNI_ENABLE_TESTS
#include "Tests/TestCaptureChecks.inl"
#endif
}

