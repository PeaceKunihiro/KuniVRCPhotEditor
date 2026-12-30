#pragma once
#include "ViewerSettings.h"
#include <winrt/Windows.Data.Json.h>

int ReadThumbnailWidth(const winrt::Windows::Data::Json::JsonObject& object);
void LoadSettings();
ViewerSettings CaptureViewerSettings();
bool SaveSettings(bool notify=true);
