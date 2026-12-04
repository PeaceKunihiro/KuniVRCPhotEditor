#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <memory>
namespace mylist {struct Reservation;}
struct WebPImage {
    UINT width{}, height{}, sourceWidth{}, sourceHeight{};
    bool animated{}, exif{}, icc{};
    std::vector<BYTE> pixels;
    std::shared_ptr<mylist::Reservation> ram;
};
WebPImage ReadWebP(const std::wstring& path, UINT maxWidth, UINT maxHeight);
