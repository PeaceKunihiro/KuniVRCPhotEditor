#include "Performance.h"
#include <algorithm>
#include <condition_variable>
#include <thread>
namespace perf {
namespace {
std::mutex mutex;std::condition_variable wake;std::atomic<bool> enabled=false,stopping=false;
Cpu cpu=DetectCpu();unsigned maximum=Limit(0,cpu),running=0,peak=0;uint64_t sequence=0;
struct Waiter {uint64_t sequence,bytes=0;Priority priority;bool essential=true,memory=false;};std::vector<Waiter*> queue;
thread_local Priority priority=Priority::Foreground;thread_local std::function<void()> check;
DWORD uiThread=0;std::function<void()> pump;
void Check(const image::Request& r){if(stopping)throw image::Error(image::Failure::Cancelled,"画像処理を終了しています。");if(check)check();if(r.check)r.check();}
}
Cpu DetectCpu(){
 Cpu c{};auto logical=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);if(logical)c.logical=logical;else c.logical=std::max(1u,std::thread::hardware_concurrency());
 DWORD size=0;GetLogicalProcessorInformationEx(RelationProcessorCore,nullptr,&size);if(size){std::vector<BYTE> bytes(size);if(GetLogicalProcessorInformationEx(RelationProcessorCore,reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(bytes.data()),&size)){unsigned n=0;for(size_t at=0;at+sizeof(DWORD)*2<=size;){auto p=reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(bytes.data()+at);if(!p->Size||p->Size>size-at)break;if(p->Relationship==RelationProcessorCore)++n;at+=p->Size;}if(n)c.physical=n;}}
 c.physical=std::clamp(c.physical,1u,c.logical);return c;
}
unsigned Limit(int mode,Cpu c){auto l=std::max(1u,c.logical),s=std::min(4u,l);return mode==2?l:mode==1?std::min(l,std::max(s,c.physical)):s;}
Cpu Hardware(){return cpu;}bool Enabled(){return enabled;}
bool Background(){return priority>=Priority::Background;}
void Configure(int mode){{std::lock_guard<std::mutex> lock(mutex);maximum=Limit(mode,cpu);enabled=true;stopping=false;}Notify();}
void Stop(){stopping=true;Notify();}void Notify(){wake.notify_all();}
Status Snapshot(){std::lock_guard<std::mutex> lock(mutex);unsigned memory=0;for(auto w:queue)memory+=w->memory;return {maximum,running,unsigned(queue.size()),memory,peak};}
void SetUiPump(const std::function<void()>& value){uiThread=GetCurrentThreadId();pump=value;}
Context::Context(Priority p,const std::function<void()>& callback):previous(priority),previousCheck(std::move(check)),oldThreadPriority(GetThreadPriority(GetCurrentThread())){priority=p;check=callback;if(GetCurrentThreadId()!=uiThread)SetThreadPriority(GetCurrentThread(),p<=Priority::Visible?THREAD_PRIORITY_NORMAL:THREAD_PRIORITY_BELOW_NORMAL);}
Context::~Context(){priority=previous;check=std::move(previousCheck);if(GetCurrentThreadId()!=uiThread&&oldThreadPriority!=THREAD_PRIORITY_ERROR_RETURN)SetThreadPriority(GetCurrentThread(),oldThreadPriority);}
Lease::~Lease(){if(active){{std::lock_guard<std::mutex> lock(mutex);--running;}Notify();}}
std::unique_ptr<Lease> Acquire(const image::Info* info,const image::Request& request,bool slot,bool minimum,bool essential){
 auto lease=std::make_unique<Lease>();if(!enabled)return lease;
 std::unique_lock<std::mutex> lock(mutex);Waiter own{++sequence,0,priority,essential};queue.push_back(&own);
 auto remove=[&]{queue.erase(std::find(queue.begin(),queue.end(),&own));Notify();};
 try{for(;;){
  lock.unlock();Check(request);lock.lock();
  if(info){auto r=request;r.budget=std::min(request.budget,mylist::RamRoom());if(!essential)r.budget/=2;if(request.informationOnly){lease->plan.work=info->format==image::Format::WebP?info->encodedBytes*2+image::MiB:image::MiB;lease->plan.total=lease->plan.work;if(lease->plan.total>r.budget)throw image::Error(image::Failure::Budget,"画像情報の設定メモリが不足しています。",lease->plan.total,r.budget);}else lease->plan=image::Fit(*info,r);own.bytes=std::max<uint64_t>(minimum?image::MiB:0,lease->plan.total);if(own.bytes>r.budget)throw image::Error(image::Failure::Budget,"設定メモリが不足しています。",own.bytes,r.budget);}
  auto available=mylist::AvailableRam();own.memory=own.bytes>available/(essential?1:2);
  bool earlier=false;for(auto w:queue)if(w!=&own&&(w->priority<own.priority||(w->priority==own.priority&&w->sequence<own.sequence))&&w->bytes<=available/(w->essential?1:2)){earlier=true;break;}
  if((!slot||running<maximum)&&!earlier&&!own.memory){
   if(own.bytes){lease->ram=mylist::ReserveRam(own.bytes,essential);if(!lease->ram){wake.wait_for(lock,std::chrono::milliseconds(20));continue;}}
   if(slot){++running;peak=std::max(peak,running);lease->active=true;}remove();return lease;
  }
  lock.unlock();if(GetCurrentThreadId()==uiThread&&pump)pump();lock.lock();wake.wait_for(lock,std::chrono::milliseconds(20));
 }}catch(...){if(!lock.owns_lock())lock.lock();remove();throw;}
}
void Retain(Pixels& pixels){mylist::RetainReservation(pixels.ram);}
}
