#pragma once
#include <cstddef>
#include <cstdint>
#include <limits>

namespace cache_capacity {
inline constexpr uint64_t MiB=1048576;
inline constexpr uint64_t MinDiskBytes=128*MiB,MaxDiskBytes=16384*MiB;
inline constexpr int DiskMiB[]{128,256,512,1024,2048,4096,8192,16384};
inline bool SupportsDiskMiB(int value){
    if(value<0||uint64_t(value)>(std::numeric_limits<size_t>::max)()/MiB)return false;
    for(int capacity:DiskMiB)if(value==capacity)return true;
    return false;
}
}
