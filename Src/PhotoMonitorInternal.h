#pragma once
#include "Stage3.h"
#include <functional>

namespace stage3 {
struct MonitorSnapshot {
    bool active;
    std::wstring status;
    std::vector<Item> items;
};

std::filesystem::path RecordingDataRoot();
Config LoadRecordingConfig();
std::string SerializeRecordingConfig(const Config& config);
bool SetMonitorDialogOpen(bool open);
MonitorSnapshot ReadMonitorSnapshot();

#ifdef KUNI_ENABLE_TESTS
void CheckRecordingSettingsDialog(const std::filesystem::path& folder, const std::function<void(HWND)>& capture);
#endif
}
