#pragma once
#include "DiskThumbnailCache.h"
#include "MdbStore.h"
#include "IdDisplayNames.h"
#include <atomic>
#include <mutex>
struct CacheExchangeOptions {
    std::filesystem::path photos,package,work;
    bool disk=true,mdb=true,names=false,findByName=false;
};
struct CacheExchangeProgress {
    std::atomic<bool> cancel{false};
    std::atomic<uint64_t> done{0},total{0},entries{0},disk{0},mdb{0},names{0},kept{0},missing{0},mismatch{0},skipped{0},errors{0};
    mutable std::mutex mutex;std::wstring phase;
    void Phase(const std::wstring& value,uint64_t count=0){std::lock_guard<std::mutex> lock(mutex);phase=value;done=0;total=count;}
    std::wstring Phase()const{std::lock_guard<std::mutex> lock(mutex);return phase;}
    void Check()const;
    std::wstring Summary()const;
};
void ExportCachePackage(const CacheExchangeOptions&,DiskThumbnailCache&,MetadataDb&,const IdNameTable&,CacheExchangeProgress&);
void ImportCachePackage(const CacheExchangeOptions&,DiskThumbnailCache&,MetadataDb&,IdNameStore*,CacheExchangeProgress&,bool preview=false);
void ShowCacheExchange(HWND,const std::function<void(HWND)>& inspect={});
bool CloseCacheExchange();
void RunCacheExchangeTests(const std::filesystem::path&,std::ostream&);
int CacheExchangeUiTest();
