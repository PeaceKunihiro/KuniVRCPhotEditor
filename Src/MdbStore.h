#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <cstdint>
#include <stdexcept>
#include "ThumbnailSource.h"
struct MdbTerm {int axis=0;std::wstring value,label;int roles=0;};
struct MdbRecord {std::wstring path,revision,text;std::vector<MdbTerm> terms;bool backup=false,failed=false,peopleReady=false;int64_t dateOffset=-1;};
struct MdbRow {std::wstring key,label;bool multiple=false;};
struct MdbConfig {bool enabled=false;int mode=0,capacityMB=100;uint64_t Limit()const{return mode==2?0:mode==1?4000000000ULL:uint64_t(capacityMB)*1000000;}};
struct MdbStatus {uint64_t bytes=0,entries=0,hits=0,parsed=0;size_t pending=0;bool working=false,deletionFailed=false;std::wstring error;uint64_t buildsRequested=0;size_t buildDone=0,buildTotal=0;bool buildPaused=false;};
struct MdbBuildResult {std::wstring folder;size_t total=0,done=0,saved=0,skipped=0,failed=0;bool cancelled=false,notify=false;};
struct MdbReadCancelled:std::runtime_error{MdbReadCancelled():std::runtime_error("MDB request cancelled") {}};
class MetadataDb {
    struct Impl;std::unique_ptr<Impl> impl;
    MdbRecord ReadInternal(const std::wstring&,int,bool,uint64_t,uint64_t,bool=false,bool* stored=nullptr,const std::function<bool()>& active={},uint64_t sampling=0);
public:
    MetadataDb();~MetadataDb();
    MetadataDb(const MetadataDb&)=delete;MetadataDb& operator=(const MetadataDb&)=delete;
    void Configure(const std::filesystem::path&,MdbConfig,std::function<MdbRecord(const std::wstring&)>,std::function<int(const std::wstring&)>,bool purge=false);
    MdbRecord Read(const std::wstring&,int priority=-1,bool includeText=true,bool requirePeople=false,const std::function<bool()>& active={});
    bool QueueBuild(const std::wstring& folder,const std::vector<std::wstring>& files,bool notify=true);
    std::vector<MdbBuildResult> TakeBuildResults();
    bool AddAvailable(const std::wstring&);
    uint64_t Ticket();
    void ExportStored(const std::filesystem::path& snapshot,const std::function<void(const MdbRecord&,const SourceDigest*)>&,const std::function<bool()>&);
    bool RememberContent(const MdbRecord&,const SourceDigest&,uint64_t);
    bool Import(const MdbRecord&,const SourceDigest&,uint64_t,bool& kept);
    // Cached probe: 1=present, 0=absent, -1=retry, <-1=unavailable.
    void SetDisplayBusy(bool);
    void Queue(const std::wstring&);
    void QueueAutomatic(const std::wstring&);
    void ConfigureAutomatic(bool enabled,int performanceMode);
    void QueueCached(const std::vector<std::wstring>&);
    void Invalidate(const std::wstring&);
    void Reconcile(const std::wstring&,const std::vector<std::wstring>&);
    std::vector<std::wstring> Labels(int axis,const std::wstring& value);
    std::vector<std::wstring> Values(int axis);
    MdbStatus Status();void WaitIdle();void Stop();
};
MdbRecord ReadMdbSource(const std::wstring&);
std::wstring MdbRevision(const std::wstring&);
