#include "MyListInternal.h"
#include "ImageDecode.h"
#include "Performance.h"
#include <webp/demux.h>
namespace mylist {
namespace {std::mutex ramMutex;uint64_t ramLimit=100000000,ramBase=0,ramUsed=0,ramRetained=0;bool reuse=true;
void ApplyBudget(){auto free=ramLimit>ramBase+ramUsed?ramLimit-ramBase-ramUsed:0;app.cache.ResizeLimit(reuse?size_t(free):0);}}
void UpdateRamBudget(uint64_t total,uint64_t base,bool enabled){std::lock_guard<std::mutex> l(ramMutex);ramLimit=total;ramBase=base;reuse=enabled;ApplyBudget();app.cache.SetLimit(reuse?size_t(ramLimit>ramBase+ramUsed?ramLimit-ramBase-ramUsed:0):0);perf::Notify();}
uint64_t AvailableRam(){std::lock_guard<std::mutex> l(ramMutex);MEMORYSTATUSEX memory{sizeof(memory)};GlobalMemoryStatusEx(&memory);auto room=ramLimit>ramBase+ramUsed?ramLimit-ramBase-ramUsed:0;return std::min<uint64_t>(room,memory.ullAvailPhys/2);}
uint64_t RamRoom(){std::lock_guard<std::mutex> l(ramMutex);MEMORYSTATUSEX memory{sizeof(memory)};GlobalMemoryStatusEx(&memory);auto room=ramLimit>ramBase+ramRetained?ramLimit-ramBase-ramRetained:0;return std::min<uint64_t>(room,memory.ullAvailPhys/2);}
void RetainReservation(const std::shared_ptr<Reservation>& r){if(!r)return;std::lock_guard<std::mutex> l(ramMutex);if(r->temporary){ramRetained+=r->bytes;r->temporary=false;}perf::Notify();}
uint64_t ReservedRam(){std::lock_guard<std::mutex> l(ramMutex);return ramUsed;}
bool MemoryBudgetLow(uint64_t budget,uint64_t used){return budget&&used>=budget-budget/10;}
bool MemoryBudgetLow(){std::lock_guard<std::mutex> lock(ramMutex);return MemoryBudgetLow(ramLimit,ramBase+ramUsed);}
std::shared_ptr<Reservation> ReserveRam(uint64_t n,bool essential){std::lock_guard<std::mutex> l(ramMutex);if(n>ramLimit||ramBase+ramUsed>ramLimit-n)return {};if(!essential&&n>(ramLimit-ramBase-ramUsed)/2)return {};auto value=std::make_shared<Reservation>();value->bytes=n;ramUsed+=n;ApplyBudget();return value;}
Reservation::~Reservation(){std::lock_guard<std::mutex> l(ramMutex);ramUsed-=bytes;if(!temporary)ramRetained-=bytes;ApplyBudget();perf::Notify();}
void ShrinkReservation(const std::shared_ptr<Reservation>& r,uint64_t n,bool retained){if(!r)return;std::lock_guard<std::mutex> l(ramMutex);Need(n<=r->bytes,"メモリ予約の拡大は再取得が必要です。");ramUsed-=r->bytes-n;if(!r->temporary)ramRetained-=r->bytes-n;else if(retained){ramRetained+=n;r->temporary=false;}r->bytes=n;ApplyBudget();perf::Notify();}
std::shared_ptr<Reservation> ReserveDecode(const fs::path& path,UINT width,UINT height,Progress& p,bool essential){
 if(perf::Enabled()){image::Request r;r.path=path;r.width=width;r.height=height;r.pixelLimit=0;r.check=[&]{p.Check();};auto info=image::Inspect(path,r.check);return perf::Acquire(&info,r,false,true,essential)->ram;}
 auto available=AvailableRam();if(!essential)available/=2;image::Request r;r.width=width;r.height=height;r.budget=available;r.pixelLimit=0;
 auto plan=image::Fit(image::Inspect(path,[&]{p.Check();}),r);auto bytes=std::max(MiB,plan.total);
 auto ram=bytes<=available?ReserveRam(bytes,essential):nullptr;if(!ram)throw image::Error(image::Failure::Budget,"共有RAMの予約を確保できません。",bytes,available);return ram;
}
Pixels DecodeImageLocal(const fs::path& path,UINT width,UINT height,uint64_t budget,Progress& p){
 p.Check();PlainAncestors(path);auto info=image::Inspect(path,[&]{p.Check();});auto ext=path.extension().wstring();
 if(!Same(ext,L".bin")&&!Same(ext,L".tmp"))Need((info.format==image::Format::Png&&Same(ext,L".png"))||(info.format==image::Format::Jpeg&&(Same(ext,L".jpg")||Same(ext,L".jpeg")))||(info.format==image::Format::WebP&&Same(ext,L".webp")),"画像形式と拡張子が一致しません。");
 image::Request r;r.path=path;r.width=width;r.height=height;r.budget=budget;r.pixelLimit=0;r.legacyWebPLimits=false;r.alwaysScale=false;r.check=[&]{if(p.cancel)throw image::Error(image::Failure::Cancelled,"画像の読込みを中止しました。");};return image::Load(r).pixels;
}
}
