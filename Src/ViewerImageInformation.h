#pragma once
#include "MetadataModel.h"
#include <wincodec.h>

struct MetadataEdit;
struct Pixels;
struct Result;

void RefreshSummaryLinks();
void ShowSummary(const PhotoSummary& summary, const std::wstring& message = L"");
Pixels Decode(IWICImagingFactory* factory, IWICBitmapFrameDecode* frame, UINT maxWidth, UINT maxHeight);
std::wstring Info(IWICBitmapDecoder* decoder, IWICBitmapFrameDecode* frame, const std::wstring& path);
void ReadWicMetadata(IWICMetadataQueryReader* reader, const std::wstring& prefix,
    std::wstring& output, int depth, int& count, bool& unsupported, bool& failed);
void LayoutSimple();
LRESULT CALLBACK SimpleProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
void UpdateEditorControls(const MetadataEdit* snapshot=nullptr,const std::wstring* validation=nullptr);
void CreateImageInformationControls();
void ApplyImageInformationResult(Result& result);
