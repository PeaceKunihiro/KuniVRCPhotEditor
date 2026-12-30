#pragma once
#include "ImageDecode.h"
#include "MyList.h"
#include <memory>
namespace perf {
enum class Priority { Foreground,Visible,Background,Prefetch };
struct Cpu {unsigned physical=1,logical=1;};
Cpu DetectCpu();unsigned Limit(int mode,Cpu);Cpu Hardware();
struct Status {unsigned limit=1,active=0,waiting=0,memoryWaiting=0,peak=0;};
void Configure(int mode);void Stop();void Notify();bool Enabled();Status Snapshot();
void SetUiPump(const std::function<void()>&);
bool Background();
struct Context {
 Priority previous;std::function<void()> previousCheck;int oldThreadPriority;
 explicit Context(Priority,const std::function<void()>& check={});~Context();
};
struct Lease {
 image::Plan plan;std::shared_ptr<mylist::Reservation> ram;bool active=false;
 ~Lease();
};
std::unique_ptr<Lease> Acquire(const image::Info*,const image::Request&,bool slot=true,bool workerMinimum=false,bool essential=true);
void Retain(Pixels&);
enum class UiTestMode { Full, Dialog, Shutdown };
void EnsureWorkers();void ShowDialog(HWND,const std::function<void(HWND)>& inspect={});int UiTest(UiTestMode mode);
void RunTests(const std::filesystem::path&,std::ostream&);
}
