#include "ViewerRuntime.h"
#include "SelfUpdate.h"

namespace {
// These values have the same meaning in the saved settings and in the running viewer.
template<class Target, class Source>
void CopyViewerPreferences(Target& target, const Source& source) {
    target.cacheMB = source.cacheMB;
    target.saveHistory = source.saveHistory;
    target.autoBackup = source.autoBackup;
    target.darkTheme = source.darkTheme;
    target.metadataSearch = source.metadataSearch;
    target.backupLimit = source.backupLimit;
    target.last = source.last;
    target.layout = source.layout;
    target.autoThumbnails = source.autoThumbnails;
    target.sideWidth = source.sideWidth;
    target.sideHeight = source.sideHeight;
    target.residentMode = source.residentMode;
    target.residentOcr = source.residentOcr;
    target.hideFileNames = source.hideFileNames;
    target.updateAttemptUtc = source.updateAttemptUtc;
    target.updateSuccessUtc = source.updateSuccessUtc;
    target.sortMode = source.sortMode;
    target.idLinks = source.idLinks;
    target.showBackupImages = source.showBackupImages;
    target.navigationIndex = source.navigationIndex;
    target.observationColors = source.observationColors;
    target.observationMB = source.observationMB;
    target.observationWrap = source.observationWrap;
    target.observationAuto = source.observationAuto;
    target.observationAutoFrequency = source.observationAutoFrequency;
    target.memoryCache = source.memoryCache;
    target.bookmarkCache = source.bookmarkCache;
    target.diskCache = source.diskCache;
    target.diskCacheMiB = source.diskCacheMiB;
    target.diskCacheMinutes = source.diskCacheMinutes;
    target.diskCacheVisits = source.diskCacheVisits;
    target.mdbEnabled = source.mdbEnabled;
    target.mdbMode = source.mdbMode;
    target.mdbCapacityMB = source.mdbCapacityMB;
    target.categoryMode = source.categoryMode;
    target.fontName = source.fontName;
    target.fontPt = source.fontPt;
    target.backgroundPath = source.backgroundPath;
    target.backgroundCopies = source.backgroundCopies;
    target.backgroundThemes = source.backgroundThemes;
    target.performanceMode = source.performanceMode;
    target.shellCategory = source.shellCategory;
    target.settingsSections = source.settingsSections;
    target.windowWidth = source.windowWidth;
    target.windowHeight = source.windowHeight;
    target.shellCollapsed = source.shellCollapsed;
    target.shellEdge = source.shellEdge;
    target.folderRefreshEnabled = source.folderRefreshEnabled;
    target.folderRefreshMinutes = source.folderRefreshMinutes;
    target.uiColors = source.uiColors;
}

void ApplyViewerSettings(ViewerSettings settings) {
    CopyViewerPreferences(app, settings);
    app.lastDirectCopyFolder = std::move(settings.lastDirectCopyFolder);
    app.navigation = std::move(settings.navigation);
    app.recent = std::move(settings.history);
    app.bookmarks = std::move(settings.bookmarks);
    app.reuseThumbnailNames = settings.reuseThumbnailNames;
    app.manualThumbnailWidth = settings.thumbnailWidth;
    app.thumbnailWidth = settings.thumbnailWidth;
    app.activeThumbnailWidth = settings.thumbnailWidth;
}
}

int ReadThumbnailWidth(const JsonObject& object) {
    auto number = object.GetNamedNumber(L"thumbnailWidth", 128);
    if (!std::isfinite(number) || number < ThumbnailMin || number > ThumbnailMax || std::fmod(number - ThumbnailMin, ThumbnailStep) != 0)
        throw std::runtime_error("thumbnail width");
    return static_cast<int>(number);
}
void LoadSettings() {
    wchar_t executable[32768];
    GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
    const auto directory = fs::path(executable).parent_path();
    app.settings = directory / L"settings.json";
    try {
        if (NormalApplicationLaunch()) {
            app.settings = SettingsDataFile(directory);
            ImportLegacySettings(directory);
        } else {
            const auto testSettings = directory / L"Data" / L"settings.json";
            if (fs::exists(testSettings)) app.settings = testSettings;
        }
        std::optional<std::string> json;
        if (fs::exists(app.settings)) json = ReadViewerSettingsFile(app.settings);
        ApplyViewerSettings(InitialViewerSettings(json, DetectWindowsDarkTheme));
    } catch (...) {
        app.settingsProtected = true;
        app.settingsError = L"設定の読込みに失敗しました。元のsettings.jsonを保全し、今回は設定を保存しません。";
    }
}

ViewerSettings CaptureViewerSettings() {
    ViewerSettings settings;
    CopyViewerPreferences(settings, app);
    settings.lastDirectCopyFolder = app.lastDirectCopyFolder;
    settings.navigation = app.navigation;
    settings.history = app.recent;
    settings.bookmarks = app.bookmarks;
    settings.reuseThumbnailNames = app.reuseThumbnailNames.load();
    // An automatic layout must not replace the width selected for manual mode.
    const int width = app.autoThumbnails ? app.manualThumbnailWidth : app.thumbnailWidth;
    settings.thumbnailWidth = std::clamp(((width + 16) / 32) * 32, ThumbnailMin, ThumbnailMax);
    return settings;
}

bool SaveSettings(bool notify) {
    if (app.settingsProtected) return false;
    try {
        auto bytes = SerializeViewerSettings(CaptureViewerSettings());
        WriteViewerSettingsFile(app.settings, bytes);
        return true;
    } catch (...) {
        if (notify) MessageBoxW(app.window, L"設定ファイルへ保存できませんでした。保存先・アクセス権を確認してください。", L"設定保存エラー", MB_OK | MB_ICONWARNING);
        return false;
    }
}
