#pragma once
#include "ThumbnailCache.h"
#include "CacheCapacity.h"
#include "ThumbnailSource.h"
#include <map>
#include <deque>
#include <thread>
#include <condition_variable>
#include <chrono>
#include <array>
#include <set>
#include <ostream>
#include <functional>
#include <optional>

// Disk I/O is confined to thumbnail workers and a maintenance worker.
class DiskThumbnailCache {
public:
    using Clock=std::chrono::steady_clock;
    struct Config {bool enabled=false;size_t limit=512ull*1024*1024;int minutes=30,visits=5;bool bookmarkPriority=false;std::vector<std::wstring> bookmarks;std::filesystem::path backupLedger;};
    struct Status {size_t bytes=0,entries=0;bool pending=false;std::wstring error;bool indexing=false,inventoryReady=false;size_t indexBytes=0;};
    enum class Inventory { Preparing, Ready, Unavailable, Changed };
    ~DiskThumbnailCache(){Stop();}
    void Configure(const std::filesystem::path&,Config);
    void Visit(const std::wstring&,Clock::time_point now=Clock::now());
    bool Eligible(const std::wstring&,Clock::time_point now=Clock::now());
    bool PriorityFolder(const std::wstring&);
    size_t PrefetchLimit(const std::wstring&);
    enum class Presence {Pending=-1,Missing=0,Present=1};
    // Index hint for MDB priority only. Never reads or validates pixel data.
    Presence Probe(const std::wstring&);
    bool Get(const std::wstring&,Pixels&,bool touch=true,bool* sourceKnown=nullptr,SourceDigest* sourceDigest=nullptr);
    bool GetSource(const std::wstring&,uint64_t,const SourceDigest&,Pixels&);
    bool Put(const std::wstring&,const std::wstring& source,const Pixels&,bool explicitFill=false,const SourceDigest* sourceDigest=nullptr,uint64_t expectedTicket=UINT64_MAX,bool preserveExisting=false,bool* kept=nullptr);
    uint64_t Ticket(){std::lock_guard<std::mutex> lock(control);return epoch;}
    Inventory GetInventory(uint64_t expected=UINT64_MAX);
    void RequireInventory(uint64_t expected);
    void WaitForInventory(uint64_t expected,const std::function<void()>& checkpoint);
    std::vector<std::wstring> StoredKeys(uint64_t expected=UINT64_MAX);
    bool ReadStored(const std::wstring&,Pixels&,bool*,SourceDigest*,uint64_t expected=UINT64_MAX);
    bool Import(const std::wstring&,const std::wstring&,const Pixels&,const SourceDigest&,uint64_t,bool& kept);
    bool EnsureBackupSpace(const std::wstring& protect);
    void Clear();
    Status GetStatus();
    bool Indexing();
    struct FolderStatus {std::wstring folder;size_t entries=0,bytes=0;};
    bool GetFolders(std::vector<FolderStatus>&);
    void WaitIdle();
    void Stop();
private:
    friend void RunV0511Tests(const std::filesystem::path&,std::ostream&);
    friend int DiskStartupTest();
    friend void RunDiskIndexTests(const std::filesystem::path&,std::ostream&);
    std::function<void()> afterScanBatch;
    std::function<void()> onHeaderRead;
    struct Entry {size_t bytes;std::filesystem::file_time_type used;std::wstring folder;std::wstring key,sourceName;uint64_t sourceSize=0,serial=0;SourceDigest sourceDigest{};bool known=false;std::filesystem::file_time_type diskStamp=used;};
    std::mutex control,io;
    std::condition_variable wake,idle;
    std::thread maintenance;
    bool stopping=false,pending=false,working=false,erase=false;
    uint64_t epoch=0,loadedEpoch=UINT64_MAX,scanEpoch=UINT64_MAX;
    Config config;
    std::filesystem::path root,loadedRoot;
    std::map<std::wstring,std::deque<Clock::time_point>> visits;
    std::vector<std::pair<std::wstring,int64_t>> pendingVisits;
    std::map<std::wstring,int64_t> folderUses;
    std::map<std::wstring,Entry> entries;
    std::multimap<std::pair<std::wstring,uint64_t>,std::wstring> sources;
    size_t usedBytes=0;
    size_t indexBytes=0,indexStagingBytes=0;
    uint64_t indexRevision=0;
    bool indexDirty=false;
    uint64_t nextSerial=0;
    std::map<std::wstring,std::filesystem::file_time_type> dirtyTouches;
    std::map<std::wstring,FolderStatus> folderStats;
    std::set<std::pair<std::filesystem::file_time_type,std::wstring>> lru;
    void ResetEntries();
    void EraseEntry(std::map<std::wstring,Entry>::iterator);
    void SetEntry(const std::wstring&,Entry);
    Status status;
    void Maintain();
    bool Snapshot(Config&,std::filesystem::path&,uint64_t&,bool allowDisabled=false);
    Inventory InventoryState(uint64_t expected) const;
    bool ReadCache(const std::wstring&,Pixels&,bool,bool*,SourceDigest*,bool,uint64_t expected=UINT64_MAX);
    bool Scan(const std::filesystem::path&,uint64_t);
    static void Describe(Entry&);
    std::optional<std::map<std::wstring,Entry>> LoadEntryIndex(const std::filesystem::path&,uint64_t,size_t&);
    void SaveEntryIndex(const std::filesystem::path&,const Config&,uint64_t,bool shutdown=false);
    void FlushTouches(const std::filesystem::path&);
    bool Readable(const std::filesystem::path&,uint64_t) const;
    std::unique_lock<std::mutex> LockForRead();
    bool Current(uint64_t);
    void DeleteFiles(const std::filesystem::path&,uint64_t);
    bool Trim(uint64_t,size_t,size_t extra=0,const std::wstring* incoming=nullptr,const std::wstring& protect=L"");
    void FolderIndex(const std::filesystem::path&,uint64_t);
    void Publish(uint64_t,const std::wstring& error=L"");
};
