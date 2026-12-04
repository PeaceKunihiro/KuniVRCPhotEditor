#pragma once
#include <windows.h>
#include <filesystem>
#include <list>
#include <mutex>
#include <string>
#include <vector>
#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <memory>
#include <array>
#include <map>
namespace mylist {struct Reservation;}
struct Pixels { UINT width = 0, height = 0; std::vector<BYTE> data; std::shared_ptr<mylist::Reservation> ram; };
// One cache is shared by the thumbnail workers. Files are opened read-only.
class ThumbnailCache {
    struct Entry { std::wstring key; std::shared_ptr<const Pixels> pixels; std::wstring sourceName; uint64_t sourceSize=0; std::array<BYTE,32> digest{}; bool known=false; };
    std::list<Entry> entries;
    std::unordered_map<std::wstring,std::list<Entry>::iterator> index;
    std::multimap<std::pair<std::wstring,uint64_t>,std::wstring> sources;
    void RemoveSource(const Entry& entry){if(!entry.known)return;auto range=sources.equal_range({entry.sourceName,entry.sourceSize});for(auto i=range.first;i!=range.second;)if(i->second==entry.key)i=sources.erase(i);else ++i;}
    std::mutex mutex;
    size_t bytes = 0;
    uint64_t epoch = 0;
    size_t limit = Limit;
    void Evict(){RemoveSource(entries.back());index.erase(entries.back().key);bytes-=entries.back().pixels->data.size();entries.pop_back();}
public:
    static constexpr size_t Limit = 128 * 1024 * 1024;
    std::atomic<unsigned> hits{0}, misses{0};
    static std::wstring Key(const std::wstring& path) {
        namespace fs = std::filesystem;
        auto key = fs::absolute(path).lexically_normal().wstring();
        return key + L"|" + std::to_wstring(fs::file_size(path)) + L"|" + std::to_wstring(fs::last_write_time(path).time_since_epoch().count());
    }
    bool Get(const std::wstring& key, Pixels& pixels,bool* known=nullptr,std::array<BYTE,32>* digest=nullptr) {
        std::shared_ptr<const Pixels> held;
        {std::lock_guard<std::mutex> lock(mutex);
            auto found=index.find(key);
            if(found==index.end()){++misses;return false;}
            auto item=found->second;held=item->pixels;if(known)*known=item->known;if(digest&&item->known)*digest=item->digest;
            entries.splice(entries.begin(),entries,item);++hits;
        }
        pixels=*held;return true;
    }
    void Erase(const std::wstring& key){std::lock_guard<std::mutex> lock(mutex);auto found=index.find(key);if(found==index.end())return;RemoveSource(*found->second);bytes-=found->second->pixels->data.size();entries.erase(found->second);index.erase(found);}
    void SetSource(const std::wstring& key,const std::wstring& name,uint64_t size,const std::array<BYTE,32>& digest,uint64_t ticket){
        std::lock_guard<std::mutex> lock(mutex);auto found=index.find(key);
        if(ticket!=epoch||found==index.end())return;
        auto& entry=*found->second;RemoveSource(entry);entry.sourceName=name;entry.sourceSize=size;entry.digest=digest;entry.known=true;sources.emplace(std::make_pair(name,size),key);
    }
    bool GetSource(const std::wstring& name,uint64_t size,const std::array<BYTE,32>& digest,Pixels& pixels){
        std::shared_ptr<const Pixels> held;
        {std::lock_guard<std::mutex> lock(mutex);
            auto range=sources.equal_range({name,size});
            for(auto i=range.first;i!=range.second;++i){auto item=index.at(i->second);
                if(item->digest!=digest)continue;
                held=item->pixels;entries.splice(entries.begin(),entries,item);++hits;break;
            }
        }
        if(!held)return false;pixels=*held;return true;
    }
    uint64_t Ticket() { std::lock_guard<std::mutex> lock(mutex); return epoch; }
    void Put(const std::wstring& key, const Pixels& pixels, uint64_t ticket = UINT64_MAX) {
        {std::lock_guard<std::mutex> lock(mutex);
            if((ticket!=UINT64_MAX&&ticket!=epoch)||index.count(key)||pixels.data.size()>limit)return;
        }
        auto copy=std::make_shared<const Pixels>(Pixels{pixels.width,pixels.height,pixels.data});
        std::lock_guard<std::mutex> lock(mutex);
        if (ticket != UINT64_MAX && ticket != epoch) return;
        if(index.count(key))return;
        if (pixels.data.size() > limit) return;
        while (!entries.empty() && bytes + pixels.data.size() > limit) { Evict(); }
        entries.push_front({ key, std::move(copy) });try{index.emplace(key,entries.begin());}catch(...){entries.pop_front();throw;}bytes += pixels.data.size();
    }
    // Explicit fills preserve all thumbnails already held by the viewer.
    bool PutAvailable(const std::wstring& key,const Pixels& pixels,uint64_t ticket) {
        {std::lock_guard<std::mutex> lock(mutex);
            if(ticket!=epoch)return false;
            if(index.count(key))return true;
            if(pixels.data.size()>limit||bytes>limit-pixels.data.size())return false;
        }
        auto copy=std::make_shared<const Pixels>(Pixels{pixels.width,pixels.height,pixels.data});
        std::lock_guard<std::mutex> lock(mutex);
        if(ticket!=epoch)return false;
        if(index.count(key))return true;
        if(pixels.data.size()>limit||bytes>limit-pixels.data.size())return false;
        entries.push_front({key,std::move(copy)});try{index.emplace(key,entries.begin());}catch(...){entries.pop_front();throw;}
        bytes+=pixels.data.size();return true;
    }
    void Clear() { std::lock_guard<std::mutex> lock(mutex); ++epoch; sources.clear(); index.clear(); entries.clear(); bytes = 0; }
    size_t Bytes() { std::lock_guard<std::mutex> lock(mutex); return bytes; }
    void ResizeLimit(size_t value){std::lock_guard<std::mutex> lock(mutex);limit=value;while(!entries.empty()&&bytes>limit)Evict();}
    void SetLimit(size_t value) {
        std::lock_guard<std::mutex> lock(mutex); limit = value; ++epoch;
        while (!entries.empty() && bytes > limit) { Evict(); }
    }
};
