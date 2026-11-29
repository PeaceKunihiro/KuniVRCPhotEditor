#pragma once
#include "ThumbnailCache.h"
#include <map>
#include <deque>
#include <thread>
#include <condition_variable>
#include <chrono>
#include <array>
#include <set>
#include <ostream>

// Disk I/O is confined to thumbnail workers and a maintenance worker.
class DiskThumbnailCache {
public:
    using Clock=std::chrono::steady_clock;
    struct Config {bool enabled=false;size_t limit=512ull*1024*1024;int minutes=30,visits=5;bool bookmarkPriority=false;std::vector<std::wstring> bookmarks;std::filesystem::path backupLedger;};
    struct Status {size_t bytes=0,entries=0;bool pending=false;std::wstring error;};
    ~DiskThumbnailCache(){Stop();}
    void Configure(const std::filesystem::path&,Config);
    void Visit(const std::wstring&,Clock::time_point now=Clock::now());
    bool Eligible(const std::wstring&,Clock::time_point now=Clock::now());
    bool PriorityFolder(const std::wstring&);
    size_t PrefetchLimit(const std::wstring&);
    enum class Presence {Pending=-1,Missing=0,Present=1};
    // Index hint for MDB priority only. Never reads or validates pixel data.
    Presence Probe(const std::wstring&);
    bool Get(const std::wstring&,Pixels&,bool touch=true);
    bool Put(const std::wstring&,const std::wstring& source,const Pixels&,bool explicitFill=false);
    bool EnsureBackupSpace(const std::wstring& protect);
    void Clear();
    Status GetStatus();
    struct FolderStatus {std::wstring folder;size_t entries=0,bytes=0;};
    bool GetFolders(std::vector<FolderStatus>&);
    void WaitIdle();
    void Stop();
private:
    friend void RunV0511Tests(const std::filesystem::path&,std::ostream&);
    struct Entry {size_t bytes;std::filesystem::file_time_type used;std::wstring folder;};
    std::mutex control,io;
    std::condition_variable wake,idle;
    std::thread maintenance;
    bool stopping=false,pending=false,working=false,erase=false;
    uint64_t epoch=0,loadedEpoch=UINT64_MAX;
    Config config;
    std::filesystem::path root,loadedRoot;
    std::map<std::wstring,std::deque<Clock::time_point>> visits;
    std::vector<std::pair<std::wstring,int64_t>> pendingVisits;
    std::map<std::wstring,int64_t> folderUses;
    std::map<std::wstring,Entry> entries;
    size_t usedBytes=0;
    std::map<std::wstring,FolderStatus> folderStats;
    std::set<std::pair<std::filesystem::file_time_type,std::wstring>> lru;
    void ResetEntries();
    void EraseEntry(std::map<std::wstring,Entry>::iterator);
    void SetEntry(const std::wstring&,Entry);
    Status status;
    void Maintain();
    bool Snapshot(Config&,std::filesystem::path&,uint64_t&);
    bool Prepare(const std::filesystem::path&);
    bool Trim(size_t,size_t extra=0,const std::wstring* incoming=nullptr,const std::wstring& protect=L"");
    void FolderIndex(const std::filesystem::path&);
    void Publish(const std::wstring& error=L"");
};
