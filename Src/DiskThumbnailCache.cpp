#define NOMINMAX
#include "DiskThumbnailCache.h"
#include "BackupManager.h"
#include "ViewerSettings.h"
#include <bcrypt.h>
#include <fstream>
#include <cwctype>
#include <cstring>
#include <stdexcept>
#include <algorithm>
namespace {
namespace fs=std::filesystem;
std::array<BYTE,32> Hash(const void* data,size_t bytes){
    return ThumbnailDigest(data,bytes);
}
std::wstring Name(const std::wstring& key){auto hash=Hash(key.data(),key.size()*sizeof(wchar_t));std::wstring s=L"k12-";for(auto b:hash){s+=L"0123456789abcdef"[b>>4];s+=L"0123456789abcdef"[b&15];}return s+L".dtc";}
bool OwnedName(std::wstring_view s){return s.size()==72&&s.substr(0,4)==L"k12-"&&s.substr(68)==L".dtc"&&s.substr(4,64).find_first_not_of(L"0123456789abcdef")==s.npos;}
bool Owned(const fs::path& p){return OwnedName(p.filename().wstring());}
bool Safe(const fs::path& p){auto flags=GetFileAttributesW(p.c_str());return flags!=INVALID_FILE_ATTRIBUTES&&!(flags&FILE_ATTRIBUTE_REPARSE_POINT);}
std::wstring Folder(const std::wstring& value){auto s=NormalizeFolderAddress(value);for(auto& c:s)c=static_cast<wchar_t>(towlower(c));return s;}
bool Under(const std::wstring& folder,const std::vector<std::wstring>& bookmarks){for(auto& p:bookmarks){const auto& root=p;if(root.empty())continue;if(folder==root||(folder.size()>root.size()&&folder.compare(0,root.size(),root)==0&&(root.back()==L'\\'||folder[root.size()]==L'\\')))return true;}return false;}
struct Header {uint32_t magic=0x31435444,width=0,height=0,keyChars=0;std::array<BYTE,32> digest{};};
constexpr size_t MaxPixels=256*256*4;
}
void DiskThumbnailCache::ResetEntries(){entries.clear();sources.clear();dirtyTouches.clear();lru.clear();folderStats.clear();usedBytes=0;++indexRevision;}
void DiskThumbnailCache::EraseEntry(std::map<std::wstring,Entry>::iterator i){if(i->second.known){auto range=sources.equal_range({i->second.sourceName,i->second.sourceSize});for(auto j=range.first;j!=range.second;)if(j->second==i->first)j=sources.erase(j);else ++j;}dirtyTouches.erase(i->first);lru.erase({i->second.used,i->first});usedBytes-=i->second.bytes;auto folder=folderStats.find(i->second.folder);if(folder!=folderStats.end()){folder->second.bytes-=i->second.bytes;if(--folder->second.entries==0)folderStats.erase(folder);}entries.erase(i);indexDirty=true;++indexRevision;}
void DiskThumbnailCache::SetEntry(const std::wstring& name,Entry value){
    auto prior=entries.find(name);if(prior!=entries.end())EraseEntry(prior);
    value.serial=++nextSerial;
    decltype(entries.begin()) inserted;try{inserted=entries.emplace(name,value).first;}catch(...){loadedEpoch=UINT64_MAX;throw;}
    try{lru.emplace(value.used,name);}catch(...){entries.erase(inserted);loadedEpoch=UINT64_MAX;throw;}
    if(value.known)sources.emplace(std::make_pair(value.sourceName,value.sourceSize),name);
    usedBytes+=value.bytes;auto& folder=folderStats[value.folder];folder.folder=value.folder;++folder.entries;folder.bytes+=value.bytes;
    indexDirty=true;++indexRevision;
}
void DiskThumbnailCache::Configure(const fs::path& path,Config value){
    if(value.limit<cache_capacity::MinDiskBytes||value.limit>cache_capacity::MaxDiskBytes||value.minutes<1||value.minutes>1440||value.visits<2||value.visits>100)throw std::runtime_error("disk cache configuration");
    for(auto& p:value.bookmarks)p=Folder(p);
    std::lock_guard<std::mutex> lock(control);
    if(!config.enabled||!value.enabled||root!=path)visits.clear();
    if(root!=path){pendingVisits.clear();erase=false;status={};status.indexing=true;}
    root=path;config=value;++epoch;pending=true;status.pending=true;
    idle.notify_all();
    if(!maintenance.joinable()){stopping=false;maintenance=std::thread([this]{Maintain();});}wake.notify_one();
}
void DiskThumbnailCache::Visit(const std::wstring& folder,Clock::time_point now){
    auto key=Folder(folder);std::lock_guard<std::mutex> lock(control);if(!config.enabled)return;
    for(auto i=visits.begin();i!=visits.end();){while(!i->second.empty()&&now-i->second.front()>std::chrono::minutes(config.minutes))i->second.pop_front();if(i->second.empty())i=visits.erase(i);else ++i;}
    if(visits.size()>=256&&!visits.count(key))visits.erase(visits.begin());auto& list=visits[key];list.push_back(now);while(list.size()>100)list.pop_front();
    auto stamp=fs::file_time_type::clock::now().time_since_epoch().count();
    pendingVisits.emplace_back(key,stamp);if(pendingVisits.size()>4096)pendingVisits.erase(pendingVisits.begin());pending=true;status.pending=true;wake.notify_one();
}
bool DiskThumbnailCache::PriorityFolder(const std::wstring& folder){auto key=Folder(folder);std::lock_guard<std::mutex> lock(control);return config.enabled&&config.bookmarkPriority&&Under(key,config.bookmarks);}
size_t DiskThumbnailCache::PrefetchLimit(const std::wstring& folder){auto key=Folder(folder);std::lock_guard<std::mutex> lock(control);return config.enabled&&config.bookmarkPriority&&Under(key,config.bookmarks)?config.limit/(256*256*4+sizeof(Header)+65536):0;}
bool DiskThumbnailCache::Eligible(const std::wstring& folder,Clock::time_point now){
    auto key=Folder(folder);std::lock_guard<std::mutex> lock(control);if(!config.enabled)return false;if(config.bookmarkPriority&&Under(key,config.bookmarks))return true;auto i=visits.find(key);if(i==visits.end())return false;
    while(!i->second.empty()&&now-i->second.front()>std::chrono::minutes(config.minutes))i->second.pop_front();return i->second.size()>=static_cast<size_t>(config.visits);
}
bool DiskThumbnailCache::Snapshot(Config& c,fs::path& p,uint64_t& ticket,bool allowDisabled){std::lock_guard<std::mutex> lock(control);c=config;p=root;ticket=epoch;return (c.enabled||allowDisabled)&&!stopping&&!erase;}
bool DiskThumbnailCache::Readable(const fs::path& path,uint64_t ticket) const {
    return loadedRoot==path&&(loadedEpoch!=UINT64_MAX||scanEpoch==ticket);
}
bool DiskThumbnailCache::Current(uint64_t ticket){
    std::lock_guard<std::mutex> lock(control);
    return !stopping&&epoch==ticket;
}
std::unique_lock<std::mutex> DiskThumbnailCache::LockForRead(){
    std::unique_lock<std::mutex> lock(io,std::defer_lock);
    if(!Indexing())lock.lock();
    else if(!lock.try_lock())return {};
    return lock;
}
#include "DiskThumbnailIndex.inl"
bool DiskThumbnailCache::Scan(const fs::path& path,uint64_t ticket){
    if(path.empty())throw std::runtime_error("empty cache path");
    // Reject junctions/symlinks both at the cache and its executable-directory parent.
    if(!Safe(path.parent_path()))throw std::runtime_error("cache parent inaccessible or redirected");
    if(!fs::exists(path))fs::create_directory(path);
    if(!Safe(path)||!fs::is_directory(path))throw std::runtime_error("cache inaccessible or redirected");
    std::map<std::wstring,int64_t> savedFolders;
    {
        std::lock_guard<std::mutex> lock(io);
        std::lock_guard<std::mutex> state(control);
        if(epoch!=ticket||stopping)return false;
        ResetEntries();loadedRoot=path;loadedEpoch=UINT64_MAX;scanEpoch=ticket;
        indexBytes=0;indexDirty=false;
        folderUses.clear();status.bytes=0;status.entries=0;status.indexing=true;status.inventoryReady=false;
    }
    auto index=path/L"folders.idx";
    if(fs::exists(index)&&Safe(index)&&fs::file_size(index)<=2*1024*1024){
        std::ifstream in(index,std::ios::binary);uint32_t magic=0,count=0;in.read(reinterpret_cast<char*>(&magic),4);in.read(reinterpret_cast<char*>(&count),4);std::map<std::wstring,int64_t> parsed;
        if(magic==0x35354644&&count<=4096){for(uint32_t n=0;n<count&&in;++n){uint32_t chars=0;int64_t stamp=0;in.read(reinterpret_cast<char*>(&chars),4);in.read(reinterpret_cast<char*>(&stamp),8);if(!chars||chars>32768){in.setstate(std::ios::failbit);break;}std::wstring name(chars,L'\0');in.read(reinterpret_cast<char*>(name.data()),chars*sizeof(wchar_t));if(in&&name.find(L'\0')==std::wstring::npos)parsed[name]=stamp;else in.setstate(std::ios::failbit);}if(in)savedFolders=std::move(parsed);}
    }
    size_t savedIndexBytes=0;
    std::optional<std::map<std::wstring,Entry>> previous;
    try{previous=LoadEntryIndex(path,ticket,savedIndexBytes);}
    catch(const std::exception&){ /* Rebuild from the cache files if the advisory index cannot be read. */ }
    bool indexChanged=!previous||IndexFileBytes(path/EntryIndexTemp)!=0;
    constexpr size_t batchSize=32;
    std::vector<std::pair<std::wstring,Entry>> batch;
    std::vector<fs::path> temporaryFiles;
    batch.reserve(batchSize);
    auto publishBatch=[&](bool complete){
        std::lock_guard<std::mutex> lock(io);
        std::lock_guard<std::mutex> state(control);
        if(epoch!=ticket||stopping)return false;
        for(auto& row:batch)SetEntry(row.first,std::move(row.second));
        batch.clear();
        if(complete){
            folderUses=std::move(savedFolders);
            loadedEpoch=ticket;scanEpoch=UINT64_MAX;
            status.inventoryReady=true;
            indexBytes=savedIndexBytes;
            indexDirty=indexChanged;
        }
        status.bytes=usedBytes;status.entries=entries.size();status.indexBytes=indexBytes;status.error.clear();
        return true;
    };
    auto publishBy=Clock::now()+std::chrono::milliseconds(20);
    WIN32_FIND_DATAW item{};
    struct Enumeration{HANDLE handle;~Enumeration(){if(handle!=INVALID_HANDLE_VALUE)FindClose(handle);}};
    Enumeration listing{FindFirstFileW((path/L"*").c_str(),&item)};
    if(listing.handle!=INVALID_HANDLE_VALUE){
        do{
            if(!Current(ticket))return false;
            if(item.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))continue;
            std::wstring name=item.cFileName;
            if(name.size()==76&&name.compare(72,4,L".tmp")==0&&OwnedName(std::wstring_view(name).substr(0,72)))temporaryFiles.push_back(path/name);
            if(!OwnedName(name))continue;
            const auto size=size_t((uint64_t(item.nFileSizeHigh)<<32)|item.nFileSizeLow);
            const auto stamp=FileStamp(item.ftLastWriteTime);
            auto saved=previous?previous->extract(name):std::map<std::wstring,Entry>::node_type{};
            if(!saved.empty()&&!saved.mapped().key.empty()&&saved.mapped().bytes==size&&saved.mapped().diskStamp==stamp){
                batch.emplace_back(std::move(name),std::move(saved.mapped()));
            }else{
                indexChanged=true;
                Entry value{size,stamp,{}};
                auto file=path/name;
                if(onHeaderRead)onHeaderRead();
                IndexHandle input(CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
                    nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
                if(input.value==INVALID_HANDLE_VALUE&&GetLastError()==ERROR_FILE_NOT_FOUND)continue;
                if(PlainIndexFile(input.value,false)){
                    auto read=[&](void* target,DWORD bytes){DWORD done=0;return ReadFile(input.value,target,bytes,&done,nullptr)&&done==bytes;};
                    Header h{};
                    if(read(&h,sizeof(h))&&(h.magic==0x31435444||h.magic==0x32435444)&&h.keyChars&&h.keyChars<=32768){
                        std::wstring key(h.keyChars,L'\0');
                        if(read(key.data(),DWORD(key.size()*sizeof(wchar_t)))&&key.find(L'\0')==key.npos){
                            value.known=h.magic==0x32435444&&read(value.sourceDigest.data(),DWORD(value.sourceDigest.size()));
                            if(h.magic==0x31435444||value.known){value.key=std::move(key);Describe(value);}
                        }
                    }
                }
                batch.emplace_back(std::move(name),std::move(value));
            }
            if(batch.size()==batchSize||Clock::now()>=publishBy){
                if(!publishBatch(false))return false;
                if(afterScanBatch)afterScanBatch();
                publishBy=Clock::now()+std::chrono::milliseconds(20);
            }
        }while(FindNextFileW(listing.handle,&item));
        if(GetLastError()!=ERROR_NO_MORE_FILES)throw std::runtime_error("cache directory enumeration");
    }else if(GetLastError()!=ERROR_FILE_NOT_FOUND)throw std::runtime_error("cache directory open");
    if(previous&&!previous->empty())indexChanged=true;
    if(!Safe(path.parent_path())||!Safe(path)){
        throw std::runtime_error("redirected cache");
    }
    if(!publishBatch(true))return false;
    for(const auto& temp:temporaryFiles){
        if(!Current(ticket))return false;
        if(Safe(path.parent_path())&&Safe(path)&&Safe(temp)&&fs::is_regular_file(temp)){
            std::error_code ec;fs::remove(temp,ec);
            if(ec)throw std::runtime_error("cache temp cleanup");
        }
    }
    return true;
}
void DiskThumbnailCache::FolderIndex(const fs::path& path,uint64_t ticket){
    std::vector<std::pair<std::wstring,int64_t>> updates;{std::lock_guard<std::mutex> lock(control);if(epoch!=ticket||stopping)return;updates.swap(pendingVisits);}if(updates.empty())return;
    for(auto& update:updates)folderUses[update.first]=update.second;
    while(folderUses.size()>4096){auto old=std::min_element(folderUses.begin(),folderUses.end(),[](auto& a,auto& b){return a.second<b.second;});folderUses.erase(old);}
    size_t indexBytes=8;for(auto& f:folderUses)indexBytes+=12+f.first.size()*sizeof(wchar_t);
    while(indexBytes>1024*1024&&!folderUses.empty()){auto old=std::min_element(folderUses.begin(),folderUses.end(),[](auto& a,auto& b){return a.second<b.second;});indexBytes-=12+old->first.size()*sizeof(wchar_t);folderUses.erase(old);}
    auto dest=path/L"folders.idx",temp=path/L"folders.idx.tmp";
    if((fs::exists(dest)&&!Safe(dest))||(fs::exists(temp)&&!Safe(temp)))throw std::runtime_error("redirected folder index");
    {std::ofstream out(temp,std::ios::binary|std::ios::trunc);uint32_t magic=0x35354644,count=static_cast<uint32_t>(folderUses.size());out.write(reinterpret_cast<char*>(&magic),4);out.write(reinterpret_cast<char*>(&count),4);for(auto& f:folderUses){uint32_t chars=static_cast<uint32_t>(f.first.size());out.write(reinterpret_cast<char*>(&chars),4);out.write(reinterpret_cast<char*>(&f.second),8);out.write(reinterpret_cast<const char*>(f.first.data()),chars*sizeof(wchar_t));}out.flush();if(!out)throw std::runtime_error("folder index write");}
    if(Current(ticket)&&!MoveFileExW(temp.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("folder index replace");
}
void DiskThumbnailCache::Publish(uint64_t ticket,const std::wstring& error){
    std::lock_guard<std::mutex> lock(control);
    if(epoch==ticket&&!stopping){
        status.bytes=usedBytes;status.entries=entries.size();status.indexBytes=indexBytes;status.error=error;
        if(loadedEpoch==UINT64_MAX)status.inventoryReady=false;
    }
}
bool DiskThumbnailCache::Trim(uint64_t ticket,size_t limit,size_t extra,const std::wstring* incoming,const std::wstring& protect){
    Config shared;{std::lock_guard<std::mutex> lock(control);if(epoch!=ticket||stopping)return false;shared=config;}
    const auto reserved=FolderIndexReserve+indexBytes+indexStagingBytes;
    if(!shared.backupLedger.empty()){
        auto available=limit>reserved?limit-reserved:0;
        if(!protect.empty()&&fs::file_size(protect)>available)return false;
        auto backups=BackupStorageUsage(shared.backupLedger);
        if(backups+usedBytes+extra>available){if(!Current(ticket))return false;auto allowance=available>usedBytes+extra?available-usedBytes-extra:0;TrimBackupStorage(shared.backupLedger,allowance,protect);backups=BackupStorageUsage(shared.backupLedger);}
        if(backups>available||extra>available-backups)return false;
        limit-=backups;
    }
    limit=limit>reserved?limit-reserved:0;
    if(usedBytes+extra<=limit)return true;
    const auto& c=shared;
    auto rank=[&](const std::wstring& f){bool priority=c.bookmarkPriority&&!f.empty()&&folderUses.count(f)&&Under(f,c.bookmarks);return std::make_pair(priority,priority?folderUses[f]:int64_t(0));};
    std::vector<std::wstring> order;for(auto& e:entries)order.push_back(e.first);
    if(c.bookmarkPriority)std::sort(order.begin(),order.end(),[&](auto& a,auto& b){auto& x=entries.at(a);auto& y=entries.at(b);auto rx=rank(x.folder),ry=rank(y.folder);return rx!=ry?rx<ry:(x.used!=y.used?x.used<y.used:a<b);});else{order.clear();for(auto& e:lru)order.push_back(e.second);}
    for(auto& name:order){if(usedBytes+extra<=limit)break;auto old=entries.find(name);
        if(incoming&&rank(*incoming)<rank(old->second.folder))return false;
        if(!Current(ticket)||!Safe(loadedRoot.parent_path())||!Safe(loadedRoot))return false;
        if(!fs::exists(loadedRoot/old->first)){EraseEntry(old);continue;}
        if(!Safe(loadedRoot/old->first))return false;
        std::error_code ec;bool removed=fs::remove(loadedRoot/old->first,ec);if(ec||!removed)return false;EraseEntry(old);
    }return usedBytes+extra<=limit;
}
DiskThumbnailCache::Presence DiskThumbnailCache::Probe(const std::wstring& key){
    fs::path path;uint64_t ticket;
    {std::lock_guard<std::mutex> lock(control);if(!config.enabled||stopping)return Presence::Missing;if(erase)return Presence::Pending;path=root;ticket=epoch;}
    std::unique_lock<std::mutex> diskLock(io,std::try_to_lock);
    if(!diskLock.owns_lock())return Presence::Pending;
    if(!Readable(path,ticket)){
        std::lock_guard<std::mutex> lock(control);
        if(!pending&&!working&&!status.error.empty())throw std::runtime_error("Disk cache index unavailable");
        return Presence::Pending;
    }
    auto found=key.size()<=32768&&entries.count(Name(key))!=0;
    {std::lock_guard<std::mutex> lock(control);if(!config.enabled||stopping)return Presence::Missing;if(ticket!=epoch||root!=path||erase)return Presence::Pending;}
    return found?Presence::Present:loadedEpoch==UINT64_MAX?Presence::Pending:Presence::Missing;
}
DiskThumbnailCache::Inventory DiskThumbnailCache::InventoryState(uint64_t expected) const {
    if(stopping||(expected!=UINT64_MAX&&epoch!=expected))return Inventory::Changed;
    if(status.indexing)return Inventory::Preparing;
    return status.inventoryReady?Inventory::Ready:Inventory::Unavailable;
}
DiskThumbnailCache::Inventory DiskThumbnailCache::GetInventory(uint64_t expected){
    std::lock_guard<std::mutex> lock(control);
    return InventoryState(expected);
}
void DiskThumbnailCache::RequireInventory(uint64_t expected){
    switch(GetInventory(expected)){
    case Inventory::Ready:return;
    case Inventory::Preparing:throw std::runtime_error("ディスクキャッシュを集計中です。");
    case Inventory::Changed:throw std::runtime_error("ディスクキャッシュの設定または保存内容が変更されたため中止しました。");
    case Inventory::Unavailable:throw std::runtime_error("ディスクキャッシュを集計できませんでした。キャッシュ設定を確認してください。");
    }
}
void DiskThumbnailCache::WaitForInventory(uint64_t expected,const std::function<void()>& checkpoint){
    for(;;){
        checkpoint();
        std::unique_lock<std::mutex> lock(control);
        if(InventoryState(expected)!=Inventory::Preparing)break;
        idle.wait_for(lock,std::chrono::milliseconds(100),[&]{return InventoryState(expected)!=Inventory::Preparing;});
    }
    checkpoint();
    RequireInventory(expected);
}
std::vector<std::wstring> DiskThumbnailCache::StoredKeys(uint64_t expected){
    Config c;fs::path path;uint64_t ticket;
    RequireInventory(expected);
    if(!Snapshot(c,path,ticket,true))throw std::runtime_error("ディスクキャッシュの一覧を取得できません。");
    std::lock_guard<std::mutex> lock(io);
    RequireInventory(expected==UINT64_MAX?ticket:expected);
    if(loadedRoot!=path||loadedEpoch==UINT64_MAX)
        throw std::runtime_error("ディスクキャッシュの一覧を集計中か、集計に失敗しました。");
    std::vector<std::wstring> result;for(auto& item:entries)if(!item.second.key.empty())result.push_back(item.second.key);return result;
}
bool DiskThumbnailCache::ReadStored(const std::wstring& key,Pixels& pixels,bool* known,SourceDigest* digest,uint64_t expected){return ReadCache(key,pixels,false,known,digest,true,expected);}
bool DiskThumbnailCache::Import(const std::wstring& key,const std::wstring& source,const Pixels& pixels,const SourceDigest& digest,uint64_t ticket,bool& kept){kept=false;return Put(key,source,pixels,true,&digest,ticket,true,&kept);}
bool DiskThumbnailCache::Get(const std::wstring& key,Pixels& pixels,bool touch,bool* sourceKnown,SourceDigest* sourceDigest){return ReadCache(key,pixels,touch,sourceKnown,sourceDigest,false);}
bool DiskThumbnailCache::ReadCache(const std::wstring& key,Pixels& pixels,bool touch,bool* sourceKnown,SourceDigest* sourceDigest,bool allowDisabled,uint64_t expected){
    struct File{HANDLE handle=INVALID_HANDLE_VALUE;~File(){if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);}} file;
    uint64_t ticket=UINT64_MAX;
    try{Config c;fs::path path;if(!Snapshot(c,path,ticket,allowDisabled)||(expected!=UINT64_MAX&&ticket!=expected))return false;
        auto name=Name(key);Entry entry;
        {
            auto diskLock=LockForRead();if(!diskLock.owns_lock())return false;
            if(!Readable(path,ticket)||!Current(ticket))return false;
            auto found=entries.find(name);if(found==entries.end())return false;
            entry=found->second;
        }
        const auto filePath=path/name;
        if(!Safe(path.parent_path())||!Safe(path))return false;
        file.handle=CreateFileW(filePath.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        if(file.handle==INVALID_HANDLE_VALUE){
            const auto error=GetLastError();
            if(error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND){
                auto diskLock=LockForRead();if(!diskLock.owns_lock())return false;
                auto found=entries.find(name);
                if(loadedRoot==path&&Current(ticket)&&found!=entries.end()&&found->second.serial==entry.serial){
                    EraseEntry(found);Publish(ticket);
                }
            }
            return false;
        }
        BY_HANDLE_FILE_INFORMATION fileInfo{};
        if(!GetFileInformationByHandle(file.handle,&fileInfo)||fileInfo.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))return false;
        auto read=[&](void* data,size_t bytes){DWORD count=0;return bytes<=MAXDWORD&&ReadFile(file.handle,data,DWORD(bytes),&count,nullptr)&&count==bytes;};
        Header h{};if(!read(&h,sizeof(h)))return false;
        bool known=h.magic==0x32435444;
        size_t bytes=static_cast<size_t>(h.width)*h.height*4;
        const auto length=(uint64_t(fileInfo.nFileSizeHigh)<<32)|fileInfo.nFileSizeLow;
        if((h.magic!=0x31435444&&!known)||!h.width||h.width>256||!h.height||h.height>256||h.keyChars!=key.size()||h.keyChars>32768||bytes>MaxPixels||length!=sizeof(h)+h.keyChars*sizeof(wchar_t)+(known?32:0)+bytes)return false;
        std::wstring stored(h.keyChars,L'\0');if(!read(stored.data(),h.keyChars*sizeof(wchar_t))||stored!=key)return false;
        SourceDigest source{};if(known&&!read(source.data(),32))return false;
        Pixels candidate{h.width,h.height,std::vector<BYTE>(bytes)};
        if(!read(candidate.data.data(),bytes))return false;
        if((known?ThumbnailBoundDigest(source,candidate.data):Hash(candidate.data.data(),bytes))!=h.digest)return false;
        {
            auto diskLock=LockForRead();if(!diskLock.owns_lock())return false;
            auto found=entries.find(name);
            if(!Readable(path,ticket)||found==entries.end()||found->second.serial!=entry.serial||known!=entry.known||(known&&source!=entry.sourceDigest))return false;
            std::lock_guard<std::mutex> lock(control);if(epoch!=ticket||(!allowDisabled&&!config.enabled)||erase||stopping)return false;
            if(touch){auto now=fs::file_time_type::clock::now();lru.erase({found->second.used,name});found->second.used=now;lru.emplace(now,name);dirtyTouches[name]=now;pending=true;status.pending=true;}
        }
        if(sourceKnown)*sourceKnown=known;if(sourceDigest&&known)*sourceDigest=source;pixels=std::move(candidate);return true;
    }catch(...){
        std::unique_lock<std::mutex> lock(io,std::try_to_lock);
        if(lock.owns_lock())Publish(ticket,L"キャッシュ読込み不可。原画像から生成します。");
        return false;
    }
}
bool DiskThumbnailCache::GetSource(const std::wstring& name,uint64_t size,const SourceDigest& digest,Pixels& pixels){
    std::vector<std::wstring> candidates;
    try{Config c;fs::path path;uint64_t ticket;if(!Snapshot(c,path,ticket))return false;
        {auto lock=LockForRead();if(!lock.owns_lock())return false;
            if(!Readable(path,ticket)||!Current(ticket))return false;
            auto range=sources.equal_range({name,size});for(auto i=range.first;i!=range.second;++i){auto& entry=entries.at(i->second);if(entry.sourceDigest==digest)candidates.push_back(entry.key);}
        }
        for(auto& key:candidates){SourceDigest actual{};bool known=false;if(Get(key,pixels,true,&known,&actual)&&known&&actual==digest&&Ticket()==ticket)return true;}
    }catch(...){}
    return false;
}
bool DiskThumbnailCache::Put(const std::wstring& key,const std::wstring& source,const Pixels& pixels,bool explicitFill,const SourceDigest* sourceDigest,uint64_t expectedTicket,bool preserveExisting,bool* kept){
    if(Indexing())return false;
    std::lock_guard<std::recursive_mutex> budgetLock(BackupStorageMutex());
    fs::path temporary;
    uint64_t ticket=UINT64_MAX;
    try{Config c;fs::path path;if(!Snapshot(c,path,ticket)||(expectedTicket!=UINT64_MAX&&expectedTicket!=ticket)||(!explicitFill&&!Eligible(fs::path(source).parent_path().wstring())))return false;
        if(key.size()>32768||!pixels.width||pixels.width>256||!pixels.height||pixels.height>256||pixels.data.size()!=static_cast<size_t>(pixels.width)*pixels.height*4)return false;
        std::lock_guard<std::mutex> diskLock(io);
        if(loadedRoot!=path||loadedEpoch==UINT64_MAX||!Current(ticket)||!Safe(path.parent_path())||!Safe(path))return false;
        auto name=Name(key);
        if(preserveExisting&&entries.count(name)){if(kept)*kept=true;return true;}
        Header h;h.width=pixels.width;h.height=pixels.height;h.keyChars=static_cast<uint32_t>(key.size());if(sourceDigest)h.magic=0x32435444;
        h.digest=sourceDigest?ThumbnailBoundDigest(*sourceDigest,pixels.data):Hash(pixels.data.data(),pixels.data.size());
        size_t bytes=sizeof(h)+key.size()*sizeof(wchar_t)+(sourceDigest?32:0)+pixels.data.size();
        if(explicitFill){auto old=entries.find(name);size_t prior=old==entries.end()?0:old->second.bytes;size_t budget=c.limit;if(!c.backupLedger.empty()){auto backups=BackupStorageUsage(c.backupLedger);budget=backups<budget?budget-backups:0;}const auto reserved=FolderIndexReserve+indexBytes+indexStagingBytes;size_t limit=budget>reserved?budget-reserved:0;
            if(bytes>limit||usedBytes-prior>limit-bytes)return false;
        }
        if(entries.count(name)){
            // A corrupt existing entry must be replaceable after a failed disk hit.
            if(fs::exists(path/name)){if(!Safe(path/name))return false;std::error_code ec;fs::remove(path/name,ec);if(ec)return false;}auto old=entries.find(name);if(old!=entries.end())EraseEntry(old);
        }
        auto folder=Folder(fs::path(source).parent_path().wstring());if(!explicitFill&&!Trim(ticket,c.limit,bytes,&folder)){Publish(ticket,L"容量整理不可。新規キャッシュ保存を省略します。");return false;}
        auto temp=path/(name+L".tmp");temporary=temp;if(fs::exists(temp)&&!Safe(temp))return false;
        {std::ofstream out(temp,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<char*>(&h),sizeof(h));out.write(reinterpret_cast<const char*>(key.data()),key.size()*sizeof(wchar_t));if(sourceDigest)out.write(reinterpret_cast<const char*>(sourceDigest->data()),32);out.write(reinterpret_cast<const char*>(pixels.data.data()),pixels.data.size());out.flush();if(!out)throw std::runtime_error("cache write");}
        bool valid;{std::lock_guard<std::mutex> lock(control);valid=epoch==ticket&&config.enabled&&!erase;
            if(valid)valid=MoveFileExW(temp.c_str(),(path/name).c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;}
        if(!valid){std::error_code ec;fs::remove(temp,ec);Publish(ticket);return false;}
        Entry value{bytes,fs::last_write_time(path/name),Folder(fs::path(source).parent_path().wstring())};
        value.key=key;value.sourceName=ThumbnailSourceName(source);
        auto separator=key.find(L'|'),next=key.find(L'|',separator+1);
        if(sourceDigest&&separator!=std::wstring::npos&&next!=std::wstring::npos){value.sourceSize=std::stoull(key.substr(separator+1,next-separator-1));value.sourceDigest=*sourceDigest;value.known=true;}
        SetEntry(name,std::move(value));Publish(ticket);return true;
    }catch(...){std::lock_guard<std::mutex> lock(io);if(!temporary.empty()&&Safe(temporary.parent_path())&&Safe(temporary)){std::error_code ec;fs::remove(temporary,ec);}Publish(ticket,L"キャッシュ保存不可。原画像は変更していません。");}
    return false;
}
bool DiskThumbnailCache::EnsureBackupSpace(const std::wstring& protect){
    std::lock_guard<std::recursive_mutex> budgetLock(BackupStorageMutex());
    if(Indexing())throw BackupCachePending();
    std::lock_guard<std::mutex> diskLock(io);
    Config c;fs::path path;uint64_t ticket;
    if(!Snapshot(c,path,ticket,true)||c.backupLedger.empty())return false;
    if(GetInventory(ticket)==Inventory::Preparing)throw BackupCachePending();
    RequireInventory(ticket);
    if(loadedRoot!=path||loadedEpoch==UINT64_MAX)
        throw std::runtime_error("ディスクキャッシュの容量を集計中か、集計に失敗しました。バックアップは保存できません。");
    bool ok=Trim(ticket,c.limit,0,nullptr,protect);
    Publish(ticket,ok?L"":L"共有容量不足：バックアップを保存できません。");
    return ok;
}
void DiskThumbnailCache::Clear(){std::lock_guard<std::mutex> lock(control);++epoch;erase=true;pending=true;status.pending=true;status.indexing=true;status.inventoryReady=false;if(!maintenance.joinable()){stopping=false;maintenance=std::thread([this]{Maintain();});}wake.notify_one();idle.notify_all();}
DiskThumbnailCache::Status DiskThumbnailCache::GetStatus(){std::lock_guard<std::mutex> lock(control);return status;}
bool DiskThumbnailCache::Indexing(){std::lock_guard<std::mutex> lock(control);return status.indexing;}
void DiskThumbnailCache::DeleteFiles(const fs::path& path,uint64_t ticket){
    if(!Safe(path.parent_path())||!Safe(path))throw std::runtime_error("redirected cache");
    for(const auto& item:fs::directory_iterator(path)){
        if(!Current(ticket))return;
        const auto filePath=item.path();
        if(!Owned(filePath)&&!(filePath.extension()==L".tmp"&&Owned(filePath.stem())))continue;
        if(!Safe(path)||!Safe(filePath))throw std::runtime_error("redirected cache");
        if(!item.is_regular_file())continue;
        std::lock_guard<std::mutex> state(control);
        if(stopping||epoch!=ticket)return;
        std::error_code error;
        fs::remove(filePath,error);
        if(error)throw std::runtime_error("cache delete");
    }
}
void DiskThumbnailCache::FlushTouches(const fs::path& path){
    for(auto& touch:dirtyTouches){
        auto entry=entries.find(touch.first);
        if(entry==entries.end()||!Safe(path)||!Safe(path/touch.first))continue;
        std::error_code error;
        fs::last_write_time(path/touch.first,touch.second,error);
        if(!error){
            entry->second.diskStamp=touch.second;
            indexDirty=true;
            ++indexRevision;
        }
    }
    dirtyTouches.clear();
}
void DiskThumbnailCache::Maintain(){
    for(;;){Config c;fs::path path;bool clear;uint64_t ticket;
        {std::unique_lock<std::mutex> lock(control);wake.wait_for(lock,std::chrono::milliseconds(250),[&]{return stopping||pending;});if(stopping)break;if(!pending)continue;c=config;path=root;clear=erase;ticket=epoch;pending=false;working=true;}
        bool checkpoint=false;
        try{
            bool needsScan;
            {
                std::lock_guard<std::mutex> lock(io);
                needsScan=clear||loadedRoot!=path||loadedEpoch==UINT64_MAX;
                if(clear){ResetEntries();loadedEpoch=UINT64_MAX;scanEpoch=UINT64_MAX;}
            }
            const bool exists=fs::exists(path);
            if(clear&&exists)DeleteFiles(path,ticket);
            if(Current(ticket)&&needsScan){
                if(c.enabled||exists)checkpoint=Scan(path,ticket);
                else{
                    std::lock_guard<std::mutex> lock(io);
                    std::lock_guard<std::mutex> state(control);
                    if(epoch==ticket&&!stopping){
                        ResetEntries();folderUses.clear();loadedRoot=path;
                        indexBytes=0;indexDirty=false;
                        loadedEpoch=ticket;scanEpoch=UINT64_MAX;
                        status.inventoryReady=true;
                    }
                }
            }
            if(Current(ticket)){
                std::lock_guard<std::recursive_mutex> budgetLock(BackupStorageMutex());
                std::lock_guard<std::mutex> lock(io);
                if(Current(ticket)&&loadedRoot==path&&loadedEpoch!=UINT64_MAX){
                    if(c.enabled||exists){
                        if(!Safe(path.parent_path())||!Safe(path))throw std::runtime_error("redirected cache");
                        FolderIndex(path,ticket);
                    }
                    FlushTouches(path);
                    if(!clear&&(c.enabled||!c.backupLedger.empty())&&Current(ticket)&&!Trim(ticket,c.limit))
                        throw std::runtime_error("cache trim");
                    Publish(ticket);
                }
            }
        }catch(...){
            std::lock_guard<std::mutex> lock(io);
            std::lock_guard<std::mutex> state(control);
            if(epoch==ticket&&!stopping){
                if(loadedEpoch==UINT64_MAX){ResetEntries();scanEpoch=UINT64_MAX;status.inventoryReady=false;}
                status.bytes=loadedRoot==path?usedBytes:0;
                status.entries=loadedRoot==path?entries.size():0;
                status.error=L"キャッシュの確認・整理に失敗しました。";
            }
        }
        {std::lock_guard<std::mutex> lock(control);if(epoch==ticket){erase=false;status.indexing=false;}idle.notify_all();}
        if(checkpoint)SaveEntryIndex(path,c,ticket);
        {std::lock_guard<std::mutex> lock(control);working=false;status.pending=pending;idle.notify_all();}
    }
}
void DiskThumbnailCache::WaitIdle(){std::unique_lock<std::mutex> lock(control);idle.wait(lock,[&]{return !pending&&!working;});}
void DiskThumbnailCache::Stop(){
    uint64_t ticket;
    {std::lock_guard<std::mutex> lock(control);if(stopping)return;stopping=true;ticket=++epoch;wake.notify_all();idle.notify_all();}
    if(maintenance.joinable())maintenance.join();
    try{
        fs::path path;
        Config c;
        {std::lock_guard<std::mutex> state(control);if(epoch!=ticket)return;path=root;c=config;}
        {
            std::lock_guard<std::mutex> lock(io);
            if(loadedRoot==path&&loadedEpoch!=UINT64_MAX&&Safe(path.parent_path()))FlushTouches(path);
        }
        SaveEntryIndex(path,c,ticket,true);
    }catch(...){ /* The next start reconciles any writes since the previous checkpoint. */ }
}

bool DiskThumbnailCache::GetFolders(std::vector<FolderStatus>& result){
    const auto ticket=Ticket();
    std::unique_lock<std::mutex> lock(io,std::try_to_lock);
    if(!lock.owns_lock()||GetInventory(ticket)!=Inventory::Ready)return false;
    std::vector<FolderStatus> rows;
    rows.reserve(folderStats.size());
    for(auto& row:folderStats)rows.push_back(row.second);
    if(GetInventory(ticket)!=Inventory::Ready)return false;
    result=std::move(rows);
    return true;
}
