#pragma once
#include "ThumbnailCache.h"
#include "SevenZip.h"
#include <commctrl.h>
#include <functional>
#include <memory>
#include <atomic>
#include <mutex>
#include <map>
#include <set>
#include <ostream>
struct sqlite3;
namespace mylist {
using Id=int64_t;
struct Config {int mode=0,gib=4,vramMiB=150;bool automatic=false;};
struct Playback {int order=0,seconds=5,effect=0,milliseconds=500,fps=15;bool random=false,repeat=false,presentation=false;};
struct List {Id id=0;std::wstring name;Playback playback;};
struct Item {Id id=0,list=0,position=0,registered=0,generation=0;std::wstring path,revision,sha,date;};
struct Progress {std::atomic<bool> cancel{false};std::atomic<uint64_t> done{0},total{0};std::mutex ioMutex;HANDLE io=nullptr;void Check()const;void Cancel();void RegisterThread();void UnregisterThread();~Progress();};
struct IoThread {Progress& progress;explicit IoThread(Progress& p):progress(p){p.RegisterThread();}~IoThread(){progress.UnregisterThread();}};
struct ImportedItem {std::wstring path;Id registered=0;std::wstring date;};
struct Resolved {std::filesystem::path path;std::wstring message;std::shared_ptr<void> hold;bool cached=false;};
struct CacheStatus {uint64_t bytes=0,limit=0;size_t files=0,protectedFiles=0;};
Config LoadConfig(const std::filesystem::path&);
void SaveConfig(const std::filesystem::path&,const Config&);
std::string EncodeConfig(const Config&);
std::wstring EncodePlayback(const Playback&);
Playback DecodePlayback(const std::wstring&);
class Store:public std::enable_shared_from_this<Store> {
    std::recursive_mutex mutex;sqlite3* db=nullptr;HANDLE owner=INVALID_HANDLE_VALUE;
    std::filesystem::path folder,cache,stage;Config config;
    std::map<std::wstring,size_t> pins;std::map<std::wstring,std::wstring> verified;
    std::set<std::wstring> eraseWhenIdle;
    void Recover(Progress* =nullptr);void Trim(uint64_t,Progress&);void Bind(const Item&,const std::wstring&,const std::wstring&);
    void Release(const std::wstring&);friend struct Pin;
    void Collect(const std::wstring&);
public:
    explicit Store(const std::filesystem::path&,Config={});~Store();
    Store(const Store&)=delete;
    std::vector<List> Lists();std::vector<Item> Items(Id,int order=0);Item Get(Id);
    Id Create(const std::wstring&,Playback={});void Rename(Id,const std::wstring&);void RemoveList(Id);
    void Settings(Id,const Playback&);size_t Add(Id,const std::vector<std::wstring>&,Progress&);
    void RemoveItem(Id);void Move(Id,int);void Specify(Id,const std::filesystem::path&,Progress&);
    void SpecifyMany(const std::vector<std::pair<Id,std::wstring>>&,Progress&);
    bool Current(Id,Id);bool CacheItem(Id,Progress&);void DropCache(Id);void Restore(Id,const std::filesystem::path&,Progress&);
    Resolved Resolve(const Item&,Progress&);std::vector<Item> Broken();
    CacheStatus Status();void Configure(Config);Config Configuration();std::filesystem::path Root()const{return folder;}
    Id Import(const std::wstring&,Playback,const std::vector<ImportedItem>&,Progress&,const std::wstring& operation={});
    std::wstring RecordImport(const std::filesystem::path&,const std::filesystem::path&,const std::wstring&);
    void ForgetOperation(const std::wstring&);void ReadyOperation(const std::wstring&);std::vector<std::wstring> PendingOperations();void RetryRecovery(Progress* =nullptr);
    void TestPoint(const std::function<void(const char*)>& f){fault=f;}std::function<void(const char*)> fault;
};
struct Reservation {uint64_t bytes=0;bool temporary=true;~Reservation();};
uint64_t RamRoom();void RetainReservation(const std::shared_ptr<Reservation>&);
std::shared_ptr<Reservation> ReserveRam(uint64_t,bool essential=true);
uint64_t AvailableRam();uint64_t ReservedRam();
void ShrinkReservation(const std::shared_ptr<Reservation>&,uint64_t,bool retained=true);
void UpdateRamBudget(uint64_t,uint64_t,bool);
Pixels DecodeImage(const std::filesystem::path&,UINT,UINT,uint64_t,Progress&);
Pixels DecodeImageLocal(const std::filesystem::path&,UINT,UINT,uint64_t,Progress&);
int RunDecodeWorker(const wchar_t* const* args);
std::wstring ImageDate(const std::filesystem::path&);
void ExportZip(Store&,Id,const std::filesystem::path&,const SevenZipOptions&,const std::wstring&,Progress&);
Id ImportZip(Store&,const std::filesystem::path&,const std::filesystem::path&,const SevenZipOptions&,const std::wstring&,Progress&);
bool ZipNeedsPassword(const std::filesystem::path&);
void Show(HWND,const std::vector<std::wstring>& add={},const std::function<void(HWND)>& inspect={},bool createSelected=false,bool embeddedTest=false,bool browsing=false,int initialAction=0);
bool Editing();bool Active();void ToggleEditing();void CategoryAction(int);bool LeaveForFiles();
void UpdateWindowTitle();void TitleUiTest(std::ostream&);
void CategoryUiTest(const std::filesystem::path&,std::ostream&);
std::vector<List> RegistrationLists();
void RegisterSelected(HWND,Id,const std::vector<std::wstring>&,const std::function<void(HWND)>& inspect={});
void ToolbarMenu(HWND);void LayoutEmbedded();
void ViewList(Id);
void EndEditing();
void StartFolderSlideshow(HWND,const std::vector<std::wstring>&);
void FolderSlideshowSettings(HWND);
void CloseFolderSlideshow(WPARAM expected=0);
bool FolderSlideshowShowing(const std::wstring&);
bool EnsureMemory(HWND,uint64_t,const std::function<bool()>& decision={},int minimumMB=0);
bool MemoryBudgetLow();
bool MemoryBudgetLow(uint64_t budget,uint64_t used);
bool Close();void ShowCacheConfiguration(HWND);std::wstring CacheUsage();
std::wstring ManagementStatus();int GalleryUiTest();
bool DrawManagementGrid(NMHDR*,LRESULT&);
void RegistrationUiTest(const std::filesystem::path&,std::ostream&);
bool EditBulk(HWND,const std::shared_ptr<Store>&,const std::vector<Item>&,const std::function<void(HWND)>& inspect={});
void RunTests(const std::filesystem::path&,std::ostream&);int UiTest();
}
