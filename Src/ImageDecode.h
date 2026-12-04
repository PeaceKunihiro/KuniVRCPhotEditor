#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ThumbnailCache.h"
#include <wincodec.h>
#include <functional>
#include <stdexcept>
#include <limits>

namespace image {
constexpr uint64_t MiB=1024ull*1024;
enum class Format { Png,Jpeg,WebP };
enum class Failure { Budget,Allocation,Invalid,Unsupported,Cancelled,Io,Codec };
struct Error:std::runtime_error {
    Failure kind;uint64_t required=0,budget=0;
    Error(Failure k,const std::string& text,uint64_t need=0,uint64_t available=0):std::runtime_error(text),kind(k),required(need),budget(available){}
};
struct Info {
    Format format=Format::Png;UINT width=0,height=0;unsigned depth=8,color=2;
    bool interlaced=false,animated=false,exif=false,icc=false;uint64_t encodedBytes=0;
};
struct Request {
    std::filesystem::path path;UINT width=256,height=256;
    uint64_t budget=(std::numeric_limits<uint64_t>::max)(),pixelLimit=64ull*1024*1024;
    bool legacyWebPLimits=true,informationOnly=false,alwaysScale=true,scheduled=false;
    IWICImagingFactory* factory=nullptr;
    std::function<void()> check;
    std::function<void(IWICBitmapDecoder*,IWICBitmapFrameDecode*)> wicMetadata;
};
struct Plan {UINT width=0,height=0;uint64_t work=0,output=0,total=0;};
struct Result {Pixels pixels;Info source;};
Info PngHeader(const BYTE*,size_t,uint64_t encodedBytes=0);
Info Inspect(const std::filesystem::path&,const std::function<void()>& check={});
Plan Estimate(const Info&,UINT width,UINT height);
Plan Fit(const Info&,const Request&);
Pixels FromWicFrame(IWICImagingFactory*,IWICBitmapFrameDecode*,const Request&,const Info* info=nullptr);
Result Load(const Request&);
Pixels LoadMemory(const BYTE*,size_t,UINT width,UINT height);
// Backend only. Callers use Load or the compatibility ReadWebP wrapper.
Result WebPBackend(const Request&,const Info&);
std::string ErrorPacket(const Error&);
Error ParseErrorPacket(const std::string&);
}
