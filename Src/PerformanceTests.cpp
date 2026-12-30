#include "Performance.h"
#include "MyListInternal.h"
#include <future>
#include <psapi.h>
#include <chrono>
#pragma comment(lib,"psapi.lib")
namespace perf {
namespace {
void Need(bool value,const char* text){if(!value)throw std::runtime_error(text);}
template<class F>void Until(F predicate){auto start=GetTickCount64();while(!predicate()){Need(GetTickCount64()-start<5000,"scheduler wait timed out");Sleep(5);}}
void Fixture(const fs::path& path){
 ComPtr<IWICImagingFactory> f;winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&f)));ComPtr<IWICStream> s;winrt::check_hresult(f->CreateStream(&s));winrt::check_hresult(s->InitializeFromFilename(path.c_str(),GENERIC_WRITE));ComPtr<IWICBitmapEncoder> e;winrt::check_hresult(f->CreateEncoder(GUID_ContainerFormatPng,nullptr,&e));winrt::check_hresult(e->Initialize(s.Get(),WICBitmapEncoderNoCache));ComPtr<IWICBitmapFrameEncode> frame;winrt::check_hresult(e->CreateNewFrame(&frame,nullptr));winrt::check_hresult(frame->Initialize(nullptr));winrt::check_hresult(frame->SetSize(7680,4320));auto format=GUID_WICPixelFormat24bppBGR;winrt::check_hresult(frame->SetPixelFormat(&format));std::vector<BYTE> row(7680*3);for(UINT y=0;y<4320;++y){for(UINT x=0;x<7680;++x){row[x*3]=BYTE(x/19+y/11);row[x*3+1]=BYTE(x*255/7680);row[x*3+2]=BYTE(y*255/4320);}winrt::check_hresult(frame->WritePixels(1,UINT(row.size()),UINT(row.size()),row.data()));}winrt::check_hresult(frame->Commit());winrt::check_hresult(e->Commit());
}
uint64_t CpuTime(){FILETIME a,b,k,u;GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u);return (uint64_t(k.dwHighDateTime)<<32|k.dwLowDateTime)+(uint64_t(u.dwHighDateTime)<<32|u.dwLowDateTime);}
}
std::vector<fs::path> MakeBenchmarkFiles(const fs::path& folder,unsigned count){
    mylist::Directory(folder);
    const auto source=folder/L"source.png";
    Fixture(source);
    std::vector<fs::path> files;
    files.reserve(count);
    for(unsigned i=0;i<count;++i){
        auto file=folder/(std::to_wstring(i)+L".png");
        fs::copy_file(source,file);
        files.push_back(std::move(file));
    }
    return files;
}

void RunTests(const fs::path& root,std::ostream& report){
 auto check=[&](bool ok,const char* text){Need(ok,text);report<<"PASS: "<<text<<std::endl;};
 check(Limit(0,{2,2})==2&&Limit(1,{2,2})==2&&Limit(2,{2,2})==2&&Limit(1,{2,4})==4&&Limit(0,{8,16})==4&&Limit(1,{8,16})==8&&Limit(2,{8,16})==16,"CPU mode limits handle small CPUs and high never below standard");auto cpu=Hardware();report<<"CPU physical="<<cpu.physical<<" logical="<<cpu.logical<<std::endl;check(cpu.physical>=1&&cpu.logical>=cpu.physical,"native topology detection returns usable counts");
 auto settings=ParseViewerSettings("{\"version\":4}");check(settings.performanceMode==0,"old settings default to standard");settings.performanceMode=2;check(ParseViewerSettings(SerializeViewerSettings(settings)).performanceMode==2,"performance mode settings round trip");
 mylist::UpdateRamBudget(64*image::MiB,0,true);Configure(0);std::atomic<unsigned> active=0,peak=0;std::vector<std::future<void>> tasks;image::Request r;
 for(int i=0;i<12;++i)tasks.push_back(std::async(std::launch::async,[&]{auto lease=Acquire(nullptr,r);auto a=++active;auto p=peak.load();while(p<a&&!peak.compare_exchange_weak(p,a)){}Sleep(35);--active;}));for(auto& t:tasks)t.get();check(peak==Limit(0,cpu)&&Snapshot().active==0,"shared gate enforces standard limit and releases all slots");
 std::vector<std::unique_ptr<Lease>> occupied;for(unsigned i=0;i<Snapshot().limit;++i)occupied.push_back(Acquire(nullptr,r));std::atomic<int> order=0;
 auto low=std::async(std::launch::async,[&]{Context context(Priority::Prefetch);auto lease=Acquire(nullptr,r);return ++order;});Until([]{return Snapshot().waiting==1;});auto high=std::async(std::launch::async,[&]{Context context(Priority::Foreground);auto lease=Acquire(nullptr,r);return ++order;});Until([]{return Snapshot().waiting==2;});occupied.pop_back();auto highOrder=high.get(),lowOrder=low.get();check(highOrder==1&&lowOrder==2,"foreground request overtakes queued prefetch when a slot becomes available");occupied.clear();
 image::Info info;info.width=info.height=512;r.width=r.height=256;mylist::UpdateRamBudget(3*image::MiB,0,true);auto held=mylist::ReserveRam(3*image::MiB);auto waiting=std::async(std::launch::async,[&]{return Acquire(&info,r);});Until([]{return Snapshot().memoryWaiting>0;});check(Snapshot().active==0,"RAM-waiting job does not occupy an execution slot");held.reset();auto admitted=waiting.get();check(admitted->ram&&Snapshot().active==1,"temporary RAM release wakes waiting work");admitted.reset();
 std::atomic<bool> cancel=false;held=mylist::ReserveRam(3*image::MiB);auto cancelled=std::async(std::launch::async,[&]{image::Request request=r;request.check=[&]{if(cancel)throw image::Error(image::Failure::Cancelled,"test");};try{Acquire(&info,request);return false;}catch(const image::Error& e){return e.kind==image::Failure::Cancelled;}});Until([]{return Snapshot().waiting>0;});cancel=true;Notify();check(cancelled.get()&&Snapshot().waiting==0,"cancel removes queued RAM wait without allocation or leaked slot");held.reset();
 held=mylist::ReserveRam(2*image::MiB);mylist::RetainReservation(held);bool shortage=false;try{Acquire(&info,r);}catch(const image::Error& e){shortage=e.kind==image::Failure::Budget;}check(shortage,"retained image shortage is distinguished from temporary memory pressure");held.reset();
 mylist::UpdateRamBudget(4*image::MiB,0,true);peak=0;active=0;tasks.clear();for(int i=0;i<6;++i)tasks.push_back(std::async(std::launch::async,[&]{auto lease=Acquire(&info,r);auto n=++active;auto p=peak.load();while(p<n&&!peak.compare_exchange_weak(p,n)){}Sleep(25);--active;}));for(auto& task:tasks)task.get();check(peak==1&&mylist::ReservedRam()==0,"RAM capacity dynamically reduces standard image concurrency to one");
 mylist::UpdateRamBudget(64*image::MiB,0,true);if(cpu.logical>4){Configure(2);std::vector<std::unique_ptr<Lease>> occupied;for(unsigned i=0;i<std::min(cpu.logical,8u);++i)occupied.push_back(Acquire(nullptr,r));Configure(0);auto queued=std::async(std::launch::async,[&]{return Acquire(nullptr,r);});bool paused=queued.wait_for(std::chrono::milliseconds(40))==std::future_status::timeout;while(occupied.size()>4)occupied.pop_back();bool stillPaused=queued.wait_for(std::chrono::milliseconds(40))==std::future_status::timeout;occupied.pop_back();auto resumed=queued.get();bool bounded=Snapshot().active<=4;resumed.reset();occupied.clear();check(paused&&stillPaused&&bounded,"decreasing limit drains existing work and blocks new starts until below the new maximum");}
 mylist::UpdateRamBudget(64*image::MiB,0,true);Configure(2);auto before=Acquire(nullptr,r);Configure(0);check(Snapshot().active==1&&Snapshot().limit==Limit(0,cpu),"mode can change while work is running");before.reset();
 held=mylist::ReserveRam(64*image::MiB);auto stoppingTask=std::async(std::launch::async,[&]{try{Acquire(&info,r);return false;}catch(const image::Error& e){return e.kind==image::Failure::Cancelled;}});Until([]{return Snapshot().waiting>0;});Stop();check(stoppingTask.get()&&Snapshot().active==0,"shutdown wakes pending work");held.reset();Configure(0);
 // Synthetic, explicitly OS-warm benchmark. Application caches are bypassed by direct Load.
 auto base=root/L"performance-images";unsigned count=std::clamp(cpu.logical*2,12u,48u);auto files=MakeBenchmarkFiles(base,count);mylist::UpdateRamBudget(512*image::MiB,0,true);
 TestReport csv(base/L"benchmark.csv");csv<<"mode,repeat,limit,files,total_ms,first_ms,cpu_percent_machine,peak_sample_private_bytes,peak_sample_ws_bytes,process_read_transfer_bytes,physical_disk_bytes,ui_latency\n";
 for(int mode=0;mode<3;++mode)for(int repeat=0;repeat<3;++repeat){
  for(auto& file:files){std::ifstream in(file,std::ios::binary);std::vector<char> buffer(65536);while(in.read(buffer.data(),buffer.size())||in.gcount()){} }
  Configure(mode);std::atomic<unsigned> done=0;std::atomic<uint64_t> first=0;std::atomic<uint64_t> localPeak=0;std::vector<std::future<void>> work;auto began=GetTickCount64(),cpuBefore=CpuTime();IO_COUNTERS ioBefore{};GetProcessIoCounters(GetCurrentProcess(),&ioBefore);
  for(auto file:files)work.push_back(std::async(std::launch::async,[&,file]{auto hr=RoInitialize(RO_INIT_MULTITHREADED);try{Context context(Priority::Visible);image::Request request;request.path=file;request.width=request.height=256;auto pixels=image::Load(request).pixels;Need(pixels.width==256&&pixels.height==144&&pixels.ram,"controlled image output retains shared RAM reservation");auto elapsed=GetTickCount64()-began,zero=uint64_t(0);first.compare_exchange_strong(zero,elapsed);++done;}catch(...){if(SUCCEEDED(hr))RoUninitialize();++done;throw;}if(SUCCEEDED(hr))RoUninitialize();}));
  uint64_t privateBytes=0,ws=0;while(done<count){PROCESS_MEMORY_COUNTERS_EX memory{};GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory));privateBytes=std::max<uint64_t>(privateBytes,memory.PrivateUsage);ws=std::max<uint64_t>(ws,memory.WorkingSetSize);Sleep(5);}for(auto& task:work)task.get();auto elapsed=std::max<uint64_t>(1,GetTickCount64()-began);auto cpuAfter=CpuTime();IO_COUNTERS ioAfter{};GetProcessIoCounters(GetCurrentProcess(),&ioAfter);csv<<mode<<','<<repeat<<','<<Snapshot().limit<<','<<count<<','<<elapsed<<','<<first<<','<<double(cpuAfter-cpuBefore)/10000/elapsed/cpu.logical*100<<','<<privateBytes<<','<<ws<<','<<ioAfter.ReadTransferCount-ioBefore.ReadTransferCount<<",NA,NA\n";csv.flush();check(mylist::ReservedRam()==0&&Snapshot().active==0&&Snapshot().waiting==0,"parallel image batch releases output RAM, slots and waiters");
 }
 report<<"BENCHMARK: "<<winrt::to_string(base.wstring())<<"/benchmark.csv; synthetic 8K PNG -> 256, OS-warm, no app caches; disk physical IO and actual UI latency not measured\n";Configure(0);
}
}
