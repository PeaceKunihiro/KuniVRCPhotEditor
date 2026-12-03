#pragma once
#include "ThumbnailCache.h"
#include <bcrypt.h>
#include <array>
#include <functional>
#include <stdexcept>
#include <cwctype>
#pragma comment(lib,"bcrypt.lib")
using SourceDigest=std::array<BYTE,32>;
inline BCRYPT_ALG_HANDLE ThumbnailHashProvider(){
    struct Provider {BCRYPT_ALG_HANDLE value=nullptr;Provider(){if(BCryptOpenAlgorithmProvider(&value,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)throw std::runtime_error("thumbnail hash provider");}~Provider(){if(value)BCryptCloseAlgorithmProvider(value,0);}};
    thread_local Provider provider;return provider.value;
}
inline SourceDigest ThumbnailDigest(const void* bytes,size_t count){
    SourceDigest value{};
    if(BCryptHash(ThumbnailHashProvider(),nullptr,0,const_cast<PUCHAR>(static_cast<const BYTE*>(bytes)),ULONG(count),value.data(),ULONG(value.size()))<0)throw std::runtime_error("thumbnail digest");
    return value;
}
inline SourceDigest ThumbnailBoundDigest(const SourceDigest& source,const std::vector<BYTE>& pixels){
    struct Hash{BCRYPT_HASH_HANDLE value=nullptr;~Hash(){if(value)BCryptDestroyHash(value);}} hash;
    if(BCryptCreateHash(ThumbnailHashProvider(),&hash.value,nullptr,0,nullptr,0,0)<0)throw std::runtime_error("bound hash");
    SourceDigest digest{};
    if(BCryptHashData(hash.value,const_cast<BYTE*>(source.data()),32,0)<0||BCryptHashData(hash.value,const_cast<BYTE*>(pixels.data()),ULONG(pixels.size()),0)<0||BCryptFinishHash(hash.value,digest.data(),32,0)<0)throw std::runtime_error("bound hash");
    return digest;
}
inline std::wstring ThumbnailSourceName(const std::wstring& path){
    auto name=std::filesystem::path(path).filename().wstring();
    if(!name.empty())CharLowerBuffW(name.data(),DWORD(name.size()));
    return name;
}
class ThumbnailSource {
    HANDLE file=INVALID_HANDLE_VALUE;
public:
    std::wstring key,name;
    uint64_t size=0;
    explicit ThumbnailSource(const std::wstring& path){
        file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        if(file==INVALID_HANDLE_VALUE)throw std::runtime_error("source is being changed or cannot be read");
        try{
            LARGE_INTEGER length{};if(!GetFileSizeEx(file,&length)||length.QuadPart<0)throw std::runtime_error("source size");
            size=uint64_t(length.QuadPart);key=ThumbnailCache::Key(path);name=ThumbnailSourceName(path);
        }catch(...){CloseHandle(file);file=INVALID_HANDLE_VALUE;throw;}
    }
    ~ThumbnailSource(){if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
    ThumbnailSource(const ThumbnailSource&)=delete;
    SourceDigest Digest(const std::function<bool()>& active={}){
        LARGE_INTEGER zero{};if(!SetFilePointerEx(file,zero,nullptr,FILE_BEGIN))throw std::runtime_error("source seek");
        struct Hash{BCRYPT_HASH_HANDLE value=nullptr;~Hash(){if(value)BCryptDestroyHash(value);}} hash;
        if(BCryptCreateHash(ThumbnailHashProvider(),&hash.value,nullptr,0,nullptr,0,0)<0)throw std::runtime_error("source hash");
        std::vector<BYTE> bytes(1024*1024);uint64_t total=0;
        for(;;){
            if(active&&!active())throw std::runtime_error("source hash cancelled");
            DWORD count=0;if(!ReadFile(file,bytes.data(),DWORD(bytes.size()),&count,nullptr))throw std::runtime_error("source read");
            if(!count)break;total+=count;
            if(BCryptHashData(hash.value,bytes.data(),count,0)<0)throw std::runtime_error("source hash");
        }
        SourceDigest digest{};if(total!=size||BCryptFinishHash(hash.value,digest.data(),DWORD(digest.size()),0)<0)throw std::runtime_error("source changed while hashing");
        return digest;
    }
};
