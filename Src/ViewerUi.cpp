#include "ViewerRuntime.h"
#include "OverwriteRecovery.h"
#include "SelfUpdate.h"
#ifdef KUNI_ENABLE_TESTS
#include "GuiTestMode.h"
#include "ImageGridAppearance.h"
#endif
#include "CacheExchange.h"
#include "MyList.h"
#include "Performance.h"
#include "PhotosLauncher.h"
#ifdef KUNI_ENABLE_TESTS
namespace perf {void Probe();}
#endif
void ReleaseBackdropMemory();
HMENU BuildViewMenu();
void RunViewAction(UINT);
#include "V048Features.h"
#include "UpdateChecker.h"
#include "LicenseUi.h"
#include "ImageExport.h"
#include "SevenZip.h"
#include <unordered_set>
#include <windowsx.h>
#include <richedit.h>
State app;
std::wstring ErrorText(HRESULT hr) {
    wchar_t* message = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, hr, 0, reinterpret_cast<wchar_t*>(&message), 0, nullptr);
    std::wstring value = message ? message : L"処理に失敗しました";
    LocalFree(message);
    wchar_t code[32]; swprintf_s(code, L" (0x%08X)", static_cast<unsigned>(hr));
    return value + code;
}
std::wstring Text(HWND control) {
    std::wstring value(GetWindowTextLengthW(control) + 1, L'\0');
    GetWindowTextW(control, value.data(), static_cast<int>(value.size()));
    value.resize(wcslen(value.c_str())); return value;
}
void Status(const std::wstring& message) {
    auto management=mylist::ManagementStatus();if(!management.empty()){SetWindowTextW(app.status,(management+L" | "+stage3::MonitorStatus()).c_str());return;}
    auto text=app.activityText.empty()?message:std::wstring(1,L"◐◓◑◒"[app.activityFrame%4])+L" "+app.activityText;
    auto monitor=stage3::MonitorStatus();if(!monitor.empty())text+=L" | Stage3: "+monitor;SetWindowTextW(app.status,text.c_str());
}
void SetActivity(const std::wstring& text){app.activityText=text;SetTimer(app.window,ActivityTimer,150,nullptr);Status(text);SetWindowTextW(app.editStatus,text.c_str());}
void StopActivity(){app.activityText.clear();KillTimer(app.window,ActivityTimer);Counts();}
void Counts(const std::wstring& message) {
    auto images=app.files.size()>=app.directories.size()?app.files.size()-app.directories.size():0;auto distinct=app.categoryMode?VisibleImages().size():images;auto selectedImages=SelectedImageCount();auto selectedFolders=app.selectedFolderCount;
    const wchar_t* limit=app.visibleThumbnailCount>=ThumbnailSlots?L"サムネイルは2048枚まで表示します。超えた分は表示しません。 | ":L"";
    Status(limit+std::to_wstring(distinct)+(app.categoryMode?L"画像（延べ"+std::to_wstring(images)+L"）":L"")+L" / "+std::to_wstring(app.allFiles.size())+L" 画像 | "+std::to_wstring(app.directories.size())+L" フォルダー | 選択: "+std::to_wstring(selectedImages)+L"画像 / "+std::to_wstring(selectedFolders)+L"フォルダー | "+message);
}

bool Same(const std::wstring& a,const std::wstring& b){return _wcsicmp(a.c_str(),b.c_str())==0;}
std::wstring Normalize(const std::wstring& value){return NormalizeFolderAddress(value);}
void RefreshHistory() {
    SendMessageW(app.history, CB_RESETCONTENT, 0, 0);
    int selected = -1;
    auto current = app.folder.empty() ? app.last : app.folder;
    for (auto& p : app.recent) {
        auto index = SendMessageW(app.history, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(p.c_str()));
        if (SameFolderAddress(p, current)) selected = static_cast<int>(index);
    }
    SendMessageW(app.history, CB_SETCURSEL, selected, 0);
    InvalidateRect(app.history, nullptr, TRUE);
}
void Queue(Job job, bool priority) {
    if(job.kind==JobKind::OpenFolder||job.kind==JobKind::Search)job.sortMode=app.sortMode;
    if(job.kind==JobKind::ImageInformation){job.previewImage=SidePreviewEnabled();try{job.sourceKey=ThumbnailCache::Key(job.path);}catch(...){}}
    { std::lock_guard<std::mutex> lock(app.mutex); if (priority) app.jobs.push_front(std::move(job)); else app.jobs.push_back(std::move(job)); }
    app.wake.notify_all();
}
#include "FolderRefresh.inl"

void Results() {
    std::deque<Result> results;
    { std::lock_guard<std::mutex> lock(app.mutex);
      for (int i = 0; i < 2 && !app.results.empty(); ++i) { results.push_back(std::move(app.results.front())); app.results.pop_front(); }
      if (!app.results.empty()) PostMessageW(app.window, WM_RESULTS, 0, 0); }
    app.wake.notify_all();
    for (auto& result : results) {
        auto& job = result.job;
        switch (job.kind) {
        case JobKind::RefreshFolder:
            FinishFolderRefresh(std::move(result));
            continue;
        case JobKind::ApplyMdb:
            HandleMdbApplyResult(result);
            continue;
        case JobKind::Backdrop:
            AcceptBackdrop(result);
            continue;
        case JobKind::Preview: {
            if(!SidePreviewEnabled()||!CurrentJob(job)||job.index!=app.selected||job.sourceKey!=app.previewSourceKey)continue;
            try{if(job.sourceKey!=ThumbnailCache::Key(job.path))result.error=L"ファイルが変更されました。ロードで再読込みしてください。";}catch(...){result.error=L"ファイルを確認できません。ロードで再読込みしてください。";}
            if(result.error.empty()&&!result.pixels.data.empty()){
                app.previewPixels=std::move(result.pixels);perf::Retain(app.previewPixels);app.previewOriginal=job.width!=1024;app.previewOriginalRequested=job.width!=1024;app.previewDedicated=true;
                ++app.previewRevision;InvalidateRect(app.preview,nullptr,FALSE);
                ScheduleOriginalPreview();Counts(job.width==1024?L"プレビュー読込み完了":L"元画像の読込み完了");
            }else Counts(L"元画像を読み込めません。プレビュー表示を継続します: "+result.error);
            continue;
        }
        case JobKind::Category:
            if(!CurrentJob(job))continue;
            if(result.progress){Counts(result.text);continue;}
            app.sorting=false;EnableWindow(app.list,TRUE);StopActivity();SetWindowTextW(app.searchButton,L"検索");UpdateEditorControls();
            if(!result.error.empty()){ScheduleThumbnails();Counts(L"カテゴリ表示に失敗: "+result.error);continue;}
            if(app.categoryMode==2){app.personRecords=std::move(result.personRecords);if(!app.priorityPerson.empty())BuildPersonView(app.personRecords,app.idNames.Snapshot(),app.priorityPerson,result);}else {app.personRecords.clear();app.priorityPerson.clear();}
            app.categoryCommitting=true;app.mdbRows=std::move(result.mdbRows);CommitDisplay(std::move(result.files),job.preserve,false,true);app.categoryCommitting=false;Layout();Counts(L"カテゴリ表示完了");continue;
        case JobKind::Sort: {
            if(!CurrentJob(job))continue;
            app.sorting=false;EnableWindow(app.list,TRUE);StopActivity();UpdateEditorControls();
            if(!result.error.empty()){Counts(L"並べ替え失敗: "+result.error);continue;}
            FlushSelectionUpdate();auto preserve=app.selected>=0?app.files[app.selected]:L"";app.restoreSelection=SelectedFiles();
            app.allFiles=std::move(result.files);std::unordered_set<std::wstring> visible(job.destinations.begin(),job.destinations.end());std::vector<std::wstring> files;for(auto& file:app.allFiles)if(visible.count(file))files.push_back(file);
            ResetCategoryView();app.categoryMode=0;app.sortMode=job.sortMode;CommitDisplay(std::move(files),preserve,false,true);SaveSettings();Layout();Counts(L"並べ替え完了");continue;
        }
        case JobKind::Search:
            if(!CurrentJob(job))continue;
            if(result.progress){Counts(result.text);continue;}
            app.searching=false;SetWindowTextW(app.searchButton,L"検索");
            if(!result.error.empty()){Counts(L"検索失敗: "+result.error);continue;}
            if(!GuardTransition([query=job.query,preserve=job.preserve]{StartSearch(query,preserve);}))continue;
            app.appliedQuery=job.query;CommitDisplay(std::move(result.files),job.preserve,false,false,job.sortMode);Counts((!job.preserve.empty()&&std::none_of(app.files.begin(),app.files.end(),[&](auto& file){return Same(file,job.preserve);})?L"選択画像は検索条件に一致しません。 ":L"")+std::wstring(L"検索完了: ")+std::to_wstring(app.files.size())+L"件"+(result.failures?L"（一部のメタデータを取得できませんでした）":L""));continue;
        case JobKind::ReadBatch:
        case JobKind::SaveBatch:
            HandleBatchResult(result);
            continue;
        case JobKind::ListBackups:
            app.backupBusy = false;
            UpdateEditorControls();
            if (CurrentJob(job) && result.error.empty()) ChooseBackupDeletion(result.backups);
            else Counts(L"バックアップ一覧取得失敗: " + result.error);
            continue;
        case JobKind::DeleteBackups:
        case JobKind::PruneBackups:
        case JobKind::MigrateBackups: {
            app.backupBusy = false;
            UpdateEditorControls();
            app.cache.Clear();
            if (!app.folder.empty()) OpenFolder(app.folder, true, L"", false);
            auto message = result.error.empty() ? L"バックアップ整理完了。削除できなかった件数: " +
                std::to_wstring(result.failures) : L"バックアップ整理失敗: " + result.error;
            if (!result.text.empty()) message += L"\r\n" + result.text;
            Counts(message);
            if (result.failures || !result.error.empty() || !result.text.empty())
                MessageBoxW(app.window, message.c_str(), L"バックアップ整理", MB_OK | MB_ICONWARNING);
            continue;
        }
        case JobKind::SaveMetadata:
            if (result.progress) { if (app.saving) SetActivity(result.text); continue; }
            StopActivity();app.saving=false; app.editorUi.Enable(true);
            if(!result.error.empty()) {
                app.afterSave={}; SetWindowTextW(app.editStatus,(L"保存失敗: "+result.error).c_str()); UpdateEditorControls();
            } else {
                ImageExportSaved(job.path,job.destination);
                auto next=std::move(app.afterSave); app.afterSave={}; app.editing=false; app.cache.Clear();
                SetWindowTextW(app.editStatus,(L"保存完了: "+job.destination).c_str());UpdateEditorControls();Layout();
                if(next){app.transitionBypass=true;next();app.transitionBypass=false;if(app.closing)return;}
                else { auto parent=fs::path(job.destination).parent_path().wstring(); OpenFolder(parent,SameFolderAddress(parent,app.folder),job.destination); }
                Counts(L"保存完了: "+job.destination);if(!result.text.empty())MessageBoxW(app.window,result.text.c_str(),L"保存後の確認",MB_OK|MB_ICONWARNING);
            }
            continue;
        case JobKind::LaunchViewer:
            if (!result.error.empty()) {
                if(result.text==L"中止")Counts(L"画像アプリの呼び出しを中止しました。");
                else{Counts(L"画像アプリを開けませんでした。");FinishImageViewerRequest(job.path,result.error,result.text==L"choose-exe");}
            } else Counts(result.text+L"へ画像の起動要求を渡しました。");
            continue;
        case JobKind::OpenFolder:
            if (!CurrentJob(job)) continue;
            app.folderPending = false;
            if (!result.error.empty()) {
                // A failed folder change keeps the old list, including unfinished work.
                for(auto& request:app.thumbnailRequests)if(request)request->store(true);
                app.thumbnailRequests.assign(app.files.size(),nullptr);ScheduleThumbnails();
                if (app.selected >= 0 && !IsFolderItem(app.selected) && app.previewPixels.data.empty())
                    Queue({ JobKind::ImageInformation, app.generation, app.selection, app.selected, app.files[app.selected], L"" }, true);
                SetWindowTextW(app.path,app.folder.c_str());UpdateNavigationControls();Counts(L"フォルダーを開けません: " + result.error); continue;
            }
            app.folderRefreshDue=0;
            if(job.userLoad)app.disk.Visit(job.path);
            app.diskPrefetchCursor=app.diskPrefetchCount=0;
            if(job.clearSearch){app.appliedQuery.clear();SetWindowTextW(app.searchEdit,L"");}
            app.mylistView=false;app.folder=job.path;app.last=job.path;app.allFiles=std::move(result.files);app.directories=std::move(result.directories);app.folderItems={app.directories.begin(),app.directories.end()};CommitNavigation(app.folder,job.navigationIndex);
            app.recent.erase(std::remove_if(app.recent.begin(),app.recent.end(),[&](auto& p){return SameFolderAddress(p,app.folder);}),app.recent.end());
            app.recent.insert(app.recent.begin(),app.folder);if(app.recent.size()>HistoryLimit)app.recent.resize(HistoryLimit);
            RefreshHistory();SetWindowTextW(app.path,app.folder.c_str());SaveSettings();app.mdb.Reconcile(app.folder,app.allFiles);app.mdb.QueueCached(app.allFiles);
            if(app.appliedQuery.empty())CommitDisplay(app.allFiles,job.preserve);else StartSearch(app.appliedQuery,job.preserve);
            continue;
        case JobKind::Thumbnail:
        case JobKind::ImageInformation:
            break; // Both results verify the source before updating the image controls.
        }
        if (!CurrentJob(job)) continue;
        if (job.kind == JobKind::Thumbnail && !job.diskPrefetch && !OwnThumbnailRequest(job)) continue;
        if (!job.sourceKey.empty()) {
            bool changed;
            try { changed = job.sourceKey != ThumbnailCache::Key(job.path); }
            catch (...) { changed = true; }
            if (changed) {
                result.error = L"ファイルが外部で変更・削除されました。ロードで再読込みしてください。";
                if (!job.diskPrefetch && job.index == app.selected) {
                    ++app.previewRevision;
                    app.previewPixels = {};
                    app.previewFailed = true;
                    InvalidateRect(app.preview, nullptr, TRUE);
                }
            }
        }
        if (job.kind == JobKind::Thumbnail) {
            if (job.manualCache) FinishManualCache(result);
            else if (job.diskPrefetch) ScheduleBookmarkPrefetch();
            else AcceptThumbnailResult(result);
        } else if (job.selection == app.selection && job.index == app.selected) {
            ApplyImageInformationResult(result);
        }
    }
    UpdateMdbDisplayPriority();
}
namespace {
bool recordBlink=false;
void UpdateRecordingControls(bool tick=false){TrayUpdate();auto on=stage3::Recording();recordBlink=on?(tick?!recordBlink:recordBlink):false;auto button=AppControl(RecordToggle);auto text=stage3::Stopping()?L"停止処理中…":on?L"記録停止":L"記録開始";EnableWindow(button,!stage3::Stopping());UpdateRecordingTooltip(on,!stage3::Stopping());SetWindowTextW(AppControl(RecordIndicator),stage3::Stopping()?L"停止処理中":on?L"記録中":L"記録停止中");if(Text(button)!=text)SetWindowTextW(button,text);InvalidateRect(button,nullptr,FALSE);InvalidateRect(AppControl(RecordIndicator),nullptr,FALSE);}
bool DrawRecording(DRAWITEMSTRUCT* draw){if(draw->CtlID!=RecordToggle&&draw->CtlID!=RecordIndicator)return false;int saved=SaveDC(draw->hDC);bool on=stage3::Recording();auto rect=draw->rcItem;
    if(draw->CtlID==RecordIndicator){PaintBackdrop(draw->hwndItem,draw->hDC,rect);auto brush=CreateSolidBrush(on&&recordBlink?RGB(220,35,35):RGB(135,135,135));auto oldBrush=SelectObject(draw->hDC,brush);auto oldPen=SelectObject(draw->hDC,GetStockObject(NULL_PEN));int size=std::min(rect.right-rect.left,rect.bottom-rect.top)-10;int x=(rect.left+rect.right-size)/2,y=(rect.top+rect.bottom-size)/2;Ellipse(draw->hDC,x,y,x+size,y+size);SelectObject(draw->hDC,oldBrush);SelectObject(draw->hDC,oldPen);DeleteObject(brush);}
    else {auto color=on?RGB(185,25,25):RGB(0,90,190);if(draw->itemState&ODS_SELECTED)color=on?RGB(140,15,15):RGB(0,65,140);auto brush=CreateSolidBrush(color);if(UsesBackdrop(draw->hwndItem)){PaintBackdrop(draw->hwndItem,draw->hDC,rect);FrameRect(draw->hDC,&rect,brush);auto inner=rect;InflateRect(&inner,-1,-1);FrameRect(draw->hDC,&inner,brush);}else FillRect(draw->hDC,&rect,brush);DeleteObject(brush);FrameRect(draw->hDC,&rect,GetSysColorBrush(COLOR_GRAYTEXT));auto font=SendMessageW(draw->hwndItem,WM_GETFONT,0,0);if(font)SelectObject(draw->hDC,reinterpret_cast<HGDIOBJ>(font));SetBkMode(draw->hDC,TRANSPARENT);SetTextColor(draw->hDC,UsesBackdrop(draw->hwndItem)?ThemeForeground():RGB(255,255,255));auto text=Text(draw->hwndItem);DrawTextW(draw->hDC,text.c_str(),-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);if(draw->itemState&ODS_FOCUS){InflateRect(&rect,-3,-3);DrawFocusRect(draw->hDC,&rect);}}
    RestoreDC(draw->hDC,saved);return true;
}
}
void Layout() { GuiShellLayout(); }
void BrowseFolder() {
    ComPtr<IFileOpenDialog> dialog;
    auto hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if(SUCCEEDED(hr)){auto start=FolderPickerStart();ComPtr<IShellItem> folder;if(!start.empty()&&SUCCEEDED(SHCreateItemFromParsingName(start.c_str(),nullptr,IID_PPV_ARGS(&folder))))dialog->SetFolder(folder.Get());}
    if (SUCCEEDED(hr)) { DWORD options = 0; hr = dialog->GetOptions(&options); if (SUCCEEDED(hr)) hr = dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM); }
    if (SUCCEEDED(hr)) hr = dialog->Show(app.window);
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
    ComPtr<IShellItem> item; if (SUCCEEDED(hr)) hr = dialog->GetResult(&item);
    PWSTR path = nullptr; if (SUCCEEDED(hr)) hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
    if (SUCCEEDED(hr)) { LoadAddress(path); CoTaskMemFree(path); } else Counts(L"フォルダー選択エラー: " + ErrorText(hr));
}
void LoadAddress(const std::wstring& address) {
    try {
        auto path = Normalize(address);
        if (!fs::is_directory(path)) throw std::runtime_error("folder");
        OpenFolder(path, SameFolderAddress(path, app.folder));
    } catch (...) { Counts(L"無効なフォルダーパスです。現在の一覧を保持します。"); }
}
bool AddBookmark(const std::wstring& address) {
    try {
        auto path = Normalize(address);
        if (!fs::is_directory(path)) throw std::runtime_error("folder");
        if (std::any_of(app.bookmarks.begin(), app.bookmarks.end(), [&](auto& p) { return SameFolderAddress(p, path); })) { Counts(L"既にブックマークに登録されています。"); return false; }
        if (app.bookmarks.size() >= 1000) { Counts(L"ブックマークの登録上限は1000件です。"); return false; }
        app.bookmarks.push_back(path); ConfigureDiskCache(); SaveSettings(); if(auto star=AppControl(7037))InvalidateRect(star,nullptr,FALSE); Counts(L"ブックマークに追加しました。"); return true;
    } catch (...) { Counts(L"ブックマークに追加できません。フォルダーを確認してください。"); return false; }
}
void RemoveBookmark(size_t index) {
    if (index >= app.bookmarks.size()) return;
    app.bookmarks.erase(app.bookmarks.begin() + index); ConfigureDiskCache(); SaveSettings(); if(auto star=AppControl(7037))InvalidateRect(star,nullptr,FALSE); Counts(L"ブックマークを削除しました。");
}
void ToggleHistorySaving() {
    app.saveHistory = !app.saveHistory;
    if (!app.saveHistory) { app.recent.clear(); if (!app.folder.empty()) app.recent.push_back(app.folder); RefreshHistory(); }
    SaveSettings(); Counts(app.saveHistory ? L"フォルダ履歴保存: ON" : L"フォルダ履歴保存: OFF（起動中のみ保持）");
}
HMENU BuildOptionsMenu() {
    auto menu=CreatePopupMenu(),appearance=CreatePopupMenu(),recording=CreatePopupMenu(),storage=CreatePopupMenu();
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(appearance),L"表示設定");
    AppendMenuW(appearance,MF_STRING,19,L"背景画像…");
    AppendMenuW(appearance,MF_STRING|((HasBackdrop()||!app.backgroundPath.empty())?0:MF_GRAYED),20,L"背景画像を解除");
    AppendMenuW(appearance,MF_STRING,18,L"フォント…");
    AppendMenuW(appearance,MF_STRING|(app.darkTheme?MF_CHECKED:0),6,L"ナイトモード");
    AppendMenuW(appearance,MF_STRING|(app.idLinks?MF_CHECKED:0),15,L"ページを開くボタン");
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(recording),L"記録・OCR");
    AppendMenuW(recording,MF_STRING,8,L"記録設定…");
    AppendMenuW(recording,MF_STRING|(app.residentMode?MF_CHECKED:0),13,L"常駐モード");
    AppendMenuW(recording,MF_STRING|(app.residentOcr?MF_CHECKED:0),14,L"常駐OCR（次回記録開始から）");
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(storage),L"保存・バックアップ");
    AppendMenuW(storage,MF_STRING,22,L"エクスポート設定…");
    AppendMenuW(storage,MF_STRING,25,L"画像アプリ起動設定…");
    AppendMenuW(storage,MF_STRING|(app.saveHistory?MF_CHECKED:0),2,L"フォルダー履歴保存");
    AppendMenuW(storage,MF_STRING|(app.autoBackup?MF_CHECKED:0),3,L"自動バックアップ");
    auto backup=L"バックアップ作成数上限："+std::to_wstring(app.backupLimit)+L"…";
    AppendMenuW(storage,MF_STRING,4,backup.c_str());
    AppendMenuW(storage,MF_STRING,5,L"バックアップ削除…");
    AppendMenuW(storage,MF_STRING,21,L"旧バックアップを移行…");
    AppendMenuW(storage,MF_STRING,26,L"上書き中断の確認…");
    AppendMenuW(menu,MF_STRING,1,L"キャッシュ設定…");
    AppendMenuW(menu,MF_STRING,23,L"マイリスト…");
    AppendMenuW(menu,MF_STRING,24,L"パフォーマンス…");
    return menu;
}
void OptionsMenu() {
    auto menu = BuildOptionsMenu();
    RECT rect{}; GetWindowRect(AppControl( Options), &rect);
    auto action = TrackUiMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN, rect.left, rect.bottom, app.window, nullptr); DestroyMenu(menu);
    RunOptionAction(action);
}
void RunOptionAction(UINT action){
    if(action==26){overwrite::ShowDialog(app.window);}
    else if(action==25){ShowImageViewerSettings();}
    else if(action==24){perf::ShowDialog(app.window);}
    else if(action==23){try{mylist::Show(app.window,SelectedFiles());}catch(const std::exception& e){MessageBoxW(app.window,winrt::to_hstring(e.what()).c_str(),L"マイリスト",MB_OK|MB_ICONERROR);}}
    else if(action==22){ShowExportSettings();}
    else if(action==21){try{if(app.saving||app.backupBusy)return;auto ledger=AppDataFile(AppDirectory(),L"backups.json");auto records=ReadBackupLedger(ledger);size_t count=0;for(auto& e:records)if(fs::path(e.path).parent_path()!=BackupStorageFolder(ledger))++count;auto message=std::to_wstring(count)+L"件の旧管理バックアップをautobackupへ移行します。元画像との対応は保持し、容量超過時は古いABから整理します。移行元は検証後にごみ箱へ移動します。続けますか？";if(!count){MessageBoxW(app.window,L"移行対象はありません。",L"バックアップ移行",MB_OK);return;}if(MessageBoxW(app.window,message.c_str(),L"バックアップ移行",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)return;Job job{JobKind::MigrateBackups,app.generation};job.destination=ledger.wstring();app.backupBusy=true;UpdateEditorControls();Queue(std::move(job));}catch(const std::exception& e){MessageBoxW(app.window,winrt::to_hstring(e.what()).c_str(),L"バックアップ移行",MB_OK|MB_ICONERROR);}catch(...){MessageBoxW(app.window,L"バックアップ管理記録を確認してください。",L"バックアップ移行",MB_OK|MB_ICONERROR);}}
    else if(action==19){ChooseBackdrop();}
    else if(action==20){ClearBackdrop();}
    else if(action==18){ShowFontDialog();}
    else if(action==17){ShowMdbDialog();}
    else if(action==16){ToggleFileNames();}
    else if(action==15){app.idLinks=!app.idLinks;RefreshSummaryLinks();SaveSettings();}
    else if(action==12){ShowDiskCacheDialog();}
    else if(action==8){stage3::ShowMonitorDialog();UpdateRecordingControls();}
    else if (action >= 3) NewOptionsAction(static_cast<int>(action));
    else if (action == 1) {
        ShowCacheSettings(0);
    } else if (action == 2) ToggleHistorySaving();
}
HMENU BuildBookmarkMenu() {
    auto menu = CreatePopupMenu(), remove = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"このアドレスを追加");
    AppendMenuW(menu,MF_STRING|(app.bookmarkCache?MF_CHECKED:0),2,app.bookmarkCache?L"ブックマーク優先：ON":L"ブックマーク優先：OFF");
    AppendMenuW(menu,MF_STRING|((app.folder.empty()||app.folderPending||app.manualCacheActive)?MF_GRAYED:0),3,L"キャッシュする");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    auto escape = [](std::wstring path) { size_t position = 0; while ((position = path.find(L'&', position)) != std::wstring::npos) { path.insert(position, 1, L'&'); position += 2; } return path; };
    for (size_t i = 0; i < app.bookmarks.size(); ++i) {
        auto label = escape(app.bookmarks[i]);
        AppendMenuW(menu, MF_STRING, 1000 + i, label.c_str()); AppendMenuW(remove, MF_STRING, 3000 + i, label.c_str());
    }
    if (app.bookmarks.empty()) { AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L"登録なし"); DestroyMenu(remove); }
    else { AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(remove), L"ブックマークを削除"); }
    return menu;
}
void RunBookmarkMenuAction(UINT action) {
    if (action == 1) AddBookmark(Text(app.path));
    else if(action==2)SetBookmarkCache(!app.bookmarkCache);
    else if(action==3)StartManualCache();
    else if (action >= 1000 && action < 1000 + app.bookmarks.size()) LoadAddress(app.bookmarks[action - 1000]);
    else if (action >= 3000 && action < 3000 + app.bookmarks.size()) RemoveBookmark(action - 3000);
}
void BookmarkMenu() {
    auto menu = BuildBookmarkMenu();
    RECT rect{}; GetWindowRect(app.shellPane?GetDlgItem(app.shellPane,7032):AppControl(Bookmarks), &rect);
    auto action = TrackUiMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN, rect.left, rect.bottom, app.window, nullptr); DestroyMenu(menu);
    RunBookmarkMenuAction(action);
}
HWND Control(LPCWSTR type, LPCWSTR text, DWORD style, int id) {
    HWND control = CreateWindowExW(_wcsicmp(type,MSFTEDIT_CLASS)==0?WS_EX_TRANSPARENT:0, type, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1, app.sideBuilding?app.side:app.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE); return control;
}
LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if(app.closing&&(message==WM_COMMAND||message==WM_TIMER))return 0;
    if(TrayMessage(window,message,wparam,lparam))return 0;
    LRESULT captionResult=0;if(UiCaptionMessage(window,message,wparam,lparam,captionResult))return captionResult;
    switch (message) {
    case WM_CREATE: {
        ConfigureDiskCache();ConfigureMdb();
        app.window = window;
        app.path = Control(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, PathEdit);
        SetWindowSubclass(app.path,AddressEditProc,110,0);
        Control(L"BUTTON",L"表示 ▼",WS_TABSTOP,ViewMenu);
        Control(L"BUTTON",L"分類 ▼",WS_TABSTOP,CategoryMenu);
        Control(L"BUTTON",L"ファイル名検索",WS_TABSTOP,SearchMode);
        Control(L"BUTTON", L"ロード", WS_TABSTOP|BS_OWNERDRAW, OpenPath); Control(L"BUTTON", L"フォルダー", WS_TABSTOP, Browse);
        Control(L"BUTTON", L"設定 ▼", WS_TABSTOP, Options); Control(L"BUTTON", L"ブックマーク ▼", WS_TABSTOP, Bookmarks);
        Control(L"BUTTON",L"戻る",WS_TABSTOP|BS_OWNERDRAW,HistoryBack);Control(L"BUTTON",L"進む",WS_TABSTOP|BS_OWNERDRAW,HistoryForward);
        Control(L"BUTTON",L"リセット",WS_TABSTOP,ResetView);Control(L"BUTTON",L"その他 ▼",WS_TABSTOP,Help);Control(L"BUTTON",L"並べ替え ▼",WS_TABSTOP,SortMenu);Control(L"BUTTON",L"マイリスト ▼",WS_TABSTOP,MyListsMenu);
        CreateBrowserTooltips();
        Control(L"BUTTON",L"記録開始",WS_TABSTOP|BS_OWNERDRAW,RecordToggle);Control(L"STATIC",L"記録停止中",SS_CENTER|SS_CENTERIMAGE,RecordIndicator);CreateRecordingTooltip();SetTimer(window,RecordTimer,500,nullptr);
        app.searchEdit=Control(L"EDIT",L"",WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP,SearchEdit);
        SendMessageW(app.searchEdit,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"検索文字列（Enter／ボタンで実行）"));
        SetWindowSubclass(app.searchEdit,SearchEditProc,40,0);app.searchButton=Control(L"BUTTON",L"検索",WS_TABSTOP,SearchButton);
        app.history = Control(L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, History);
        app.placement = Control(L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_TABSTOP, Placement);
        for (auto label : { L"サイドビュー: 右", L"サイドビュー: 左", L"サイドビュー: 下", L"サイドビュー: なし" }) SendMessageW(app.placement, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendMessageW(app.placement, CB_SETCURSEL, app.layout == L"left" ? 1 : app.layout == L"bottom" ? 2 : app.layout == L"none" ? 3 : 0, 0);
        app.list = CreateImageGrid(app.window,Images);
        SetWindowSubclass(app.list, ImagesProc, 1, 0);
        ListView_SetExtendedListViewStyle(app.list, LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP);
        UpdateThumbnailSpacing();
        app.thumbs = CreateThumbnails(app.activeThumbnailWidth, app.slotLimit, app.imageBytes);
        if (!app.thumbs) return -1;
        mylist::UpdateRamBudget(uint64_t(app.cacheMB)*1000000,app.imageBytes,app.memoryCache); ListView_SetImageList(app.list, app.thumbs, LVSIL_NORMAL);
        CreateCategoryBar();
        CreateSideView();app.sideBuilding=true;
        app.preview = Control(L"KuniPreview", L"", 0, 0);
        app.metadataTabs = Control(WC_TABCONTROLW, L"", WS_TABSTOP | WS_CLIPSIBLINGS, MetadataTabs);
        for (auto label : { L"シンプル", L"詳細", L"OCR" }) { TCITEMW item{}; item.mask = TCIF_TEXT; item.pszText = const_cast<LPWSTR>(label); TabCtrl_InsertItem(app.metadataTabs, TabCtrl_GetItemCount(app.metadataTabs), &item); }
        CreateMdbApplyUi();CreateObservation();
        CreateImageInformationControls();
        app.editorUi.Create(app.side);CreateOcrUi();app.sideBuilding=false;UpdateEditorControls();
        app.status = Control(L"STATIC", L"フォルダーを選択してください。", SS_LEFT, 0);
        GuiShellCreate();InstallBackdropControls();SetAppFont(app.fontName,app.fontPt,false);RefreshHistory(); ApplyTheme(); Layout(); perf::Configure(app.performanceMode);perf::SetUiPump([]{MSG m{};while(PeekMessageW(&m,app.window,WM_RESULTS,WM_RESULTS,PM_REMOVE))DispatchMessageW(&m);});app.activeWorkers=2;app.searchWorker=std::thread(SearchWorker);app.worker=std::thread(Worker,false,0u);perf::EnsureWorkers();
        if(!app.backgroundPath.empty())RequestBackdrop(app.backgroundPath);
        if (!app.settingsError.empty()) MessageBoxW(window, app.settingsError.c_str(), L"設定読込みエラー", MB_OK | MB_ICONWARNING);
        if (!app.last.empty()) { SetWindowTextW(app.path, app.last.c_str()); OpenFolder(app.last,false,L"",false); }
        return 0;
    }
    case WM_PRINTCLIENT: {RECT r{};GetClientRect(window,&r);PaintBackdrop(window,reinterpret_cast<HDC>(wparam),r);DrawUiCaption(reinterpret_cast<HDC>(wparam));return 0;}
    case WM_ERASEBKGND: {RECT r{};GetClientRect(window,&r);PaintBackdrop(window,reinterpret_cast<HDC>(wparam),r);if(app.layout!=L"none"){auto brush=CreateSolidBrush(app.darkTheme?RGB(70,70,70):RGB(210,210,210));FillRect(reinterpret_cast<HDC>(wparam),&app.splitter,brush);DeleteObject(brush);}DrawUiCaption(reinterpret_cast<HDC>(wparam));return 1;}
    case WM_SETTINGCHANGE: case WM_THEMECHANGED: app.imageLabelsDirty = true; ApplyTheme();return 0;
    case WM_SYSCOLORCHANGE: app.imageLabelsDirty = true; ApplyTheme();EnumChildWindows(window,[](HWND child,LPARAM){SendMessageW(child,WM_SYSCOLORCHANGE,0,0);return TRUE;},0);return 0;
    case WM_MEASUREITEM: {auto measure=reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);if(measure->CtlType==ODT_COMBOBOX){measure->itemHeight=UiControlHeight()-6;return TRUE;}break;}
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN: return ThemeControlColor(reinterpret_cast<HDC>(wparam),reinterpret_cast<HWND>(lparam));
    case WM_APPCOMMAND: {int command=GET_APPCOMMAND_LPARAM(lparam);if(command==APPCOMMAND_BROWSER_BACKWARD||command==APPCOMMAND_BROWSER_FORWARD){NavigateHistory(command==APPCOMMAND_BROWSER_BACKWARD?-1:1);return TRUE;}break;}
    case WM_DRAWITEM: if(DrawBrowserButton(reinterpret_cast<DRAWITEMSTRUCT*>(lparam)))return TRUE;if(DrawOcrButton(reinterpret_cast<DRAWITEMSTRUCT*>(lparam)))return TRUE;if(DrawRecording(reinterpret_cast<DRAWITEMSTRUCT*>(lparam)))return TRUE;if(ThemeDrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(lparam)))return TRUE;break;
    case WM_SETCURSOR: {POINT p{};GetCursorPos(&p);ScreenToClient(window,&p);if(PtInRect(&app.splitter,p)){SetCursor(LoadCursorW(nullptr,app.layout==L"bottom"?IDC_SIZENS:IDC_SIZEWE));return TRUE;}break;}
    case WM_LBUTTONDOWN: {POINT p{GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};if(PtInRect(&app.splitter,p)){app.draggingSplitter=true;SetCapture(window);return 0;}break;}
    case WM_MOUSEMOVE: if(app.draggingSplitter){MoveSplitterAt(lparam);return 0;}break;
    case WM_LBUTTONUP: if(app.draggingSplitter){MoveSplitterAt(lparam);app.draggingSplitter=false;ReleaseCapture();LayoutSideView(true);Layout();FlushSplitterPaint();SaveSettings();return 0;}break;
    case WM_CAPTURECHANGED: if(app.draggingSplitter){app.draggingSplitter=false;LayoutSideView(true);Layout();FlushSplitterPaint();SaveSettings();}break;
    case overwrite::NotifyMessage: if(!app.closing)overwrite::NotifyAtStartup(window);return 0;
    case WM_APP+36: mylist::CloseFolderSlideshow(wparam);return 0;
    case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lparam)->ptMinTrackSize={960,540};return 0;
    case WM_ENTERSIZEMOVE: app.sizingWindow=true;return 0;
    case WM_EXITSIZEMOVE: app.sizingWindow=false;LayoutSideView(true);return 0;
    case WM_SIZE: if (wparam != SIZE_MINIMIZED) {if(wparam!=SIZE_MAXIMIZED){RECT wr{};GetWindowRect(window,&wr);app.windowWidth=std::max(960L,wr.right-wr.left);app.windowHeight=std::max(540L,wr.bottom-wr.top);}Layout();} return 0;
    case WM_TIMER:
        if(wparam==RecordTimer){PollImageExport();ObservationTick();RefreshMdbApplyUi();MdbTick();ScheduleBookmarkPrefetch();PollUpdateChecker();PollManualMdbBuild();stage3::AutoTick();TickFolderRefresh();UpdateRecordingControls(true);RefreshOcrUi();RefreshPreview();if(!app.previewOriginalRequested)ScheduleOriginalPreview();CheckMemoryWarning();return 0;}
        if(wparam==ActivityTimer){++app.activityFrame;Status(L"");return 0;}
        if (wparam == ZoomTimer) { ApplyThumbnailSize(); return 0; }
        if (wparam == ThumbnailTimer) { KillTimer(window, ThumbnailTimer); ScheduleThumbnails(); return 0; } break;
    case WM_APP+4: RefreshPreview();return 0;
    case WM_COMMAND:
        if(OcrCommand(LOWORD(wparam),HIWORD(wparam)))return 0;
        if(app.closing)return 0;
        FlushSelectionUpdate();
        if(GuiShellCommand(wparam,lparam))return 0; switch (LOWORD(wparam)) {
        case 1200:
            {auto edit=app.editing?app.editorUi.Read():MetadataEdit{};auto error=edit.Validate();
            if(app.editing&&!app.saving&&error.empty())SetWindowTextW(app.editStatus,edit.Changed()?L"変更あり（保存まで画像は変更されません）。":L"編集中（変更なし）。");
            UpdateEditorControls(&edit,&error);} break;
        case EditMetadata:
            BeginMetadataEdit();break;
        case SaveMetadata: StartSave(); break;
        case CancelMetadata:
            if(app.saving&&!app.batchFiles.empty()){app.cancelBatch=true;SetWindowTextW(app.editStatus,L"現在の画像の保存完了後に中止します…");}else if(!app.saving){app.editing=false;app.batchLoading=false;app.batchFiles.clear();app.batchMetadata.clear();SetWindowTextW(app.editStatus,L"編集をキャンセルしました。");UpdateEditorControls();Layout();}break;
        case SearchButton: if(app.searching||app.sorting)CancelSearch();else StartSearch(Text(app.searchEdit));break;
        case RecordToggle: stage3::ToggleRecording();UpdateRecordingControls();Counts();break;
        case ResetView: ResetViewer();break;

        case HistoryBack: NavigateHistory(-1);break;
        case HistoryForward: NavigateHistory(1);break;
        case SearchMode: NewOptionsAction(7);Layout();break;
        case ViewMenu: ShowViewMenu();break;
        case CategoryMenu: ShowCategoryMenu();break;
        case MyListsMenu: mylist::ToolbarMenu(window);break;
        case SortMenu: {auto menu=CreatePopupMenu();const wchar_t* labels[]{L"ファイル名 昇順",L"ファイル名 降順",L"作成日 昇順",L"作成日 降順"};for(int i=0;i<4;++i)AppendMenuW(menu,MF_STRING|(!app.categoryMode&&i==app.sortMode?MF_CHECKED:0),i+1,labels[i]);if(app.categoryMode)AppendMenuW(menu,MF_STRING|MF_GRAYED,0,L"選択すると通常一覧へ切替");RECT r{};GetWindowRect(app.shellPane?GetDlgItem(app.shellPane,7103):AppControl(SortMenu),&r);auto action=TrackUiMenu(menu,TPM_RETURNCMD,r.left,r.bottom,window,nullptr);DestroyMenu(menu);if(action>=1&&action<=4)RequestSort(action-1);Layout();break;}
        case Help: {
            auto menu=CreatePopupMenu();
            bool compact=!IsWindowVisible(AppControl(Options));
            if(compact){
                AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(BuildViewMenu()),L"表示");
                AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(BuildOptionsMenu()),L"設定");
                AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            }
            AppendMenuW(menu,MF_STRING,9001,L"更新確認…");
            AppendMenuW(menu,MF_STRING,9003,L"簡単な使い方…");
            AppendMenuW(menu,MF_STRING,9004,L"ライセンス情報…");
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            AppendMenuW(menu,MF_STRING,9005,L"閲覧状態をリセット");
            RECT r{};GetWindowRect(AppControl(Help),&r);
            auto action=TrackUiMenu(menu,TPM_RETURNCMD,r.left,r.bottom,window,nullptr);DestroyMenu(menu);
            if(action==9001)ShowUpdateChecker(window);
            else if(action==9003)ShowQuickHelp();
            else if(action==9004)ShowLicenseInfo();
            else if(action==9005)ResetViewer();
            else if(compact)RunViewAction(action);
            break;
        }
        case OpenPath: LoadAddress(Text(app.path)); break;
        case Browse: BrowseFolder(); break;
        case Options: OptionsMenu(); break;
        case Bookmarks: BookmarkMenu(); break;
        case History: if (HIWORD(wparam) == CBN_SELCHANGE) { auto index = SendMessageW(app.history, CB_GETCURSEL, 0, 0); if (index >= 0 && size_t(index) < app.recent.size()) LoadAddress(app.recent[index]); } break;
        case Placement: if (HIWORD(wparam) == CBN_SELCHANGE) { auto index = SendMessageW(app.placement, CB_GETCURSEL, 0, 0); auto layout=index==1?L"left":index==2?L"bottom":index==3?L"none":L"right";auto apply=[layout]{app.layout=layout;SendMessageW(app.placement,CB_SETCURSEL,app.layout==L"left"?1:app.layout==L"bottom"?2:app.layout==L"none"?3:0,0);Layout();SaveSettings();};if(GuardTransition(apply))apply();else SendMessageW(app.placement,CB_SETCURSEL,app.layout==L"left"?1:app.layout==L"bottom"?2:app.layout==L"none"?3:0,0); } break;
        } return 0;
    case WM_NOTIFY:
        if(RecordingTooltipNotify(reinterpret_cast<NMHDR*>(lparam)))return 0;
        if(reinterpret_cast<NMHDR*>(lparam)->code==NM_CUSTOMDRAW)return ThemeNotify(reinterpret_cast<NMHDR*>(lparam));
        if (reinterpret_cast<NMHDR*>(lparam)->hwndFrom == app.metadataTabs && reinterpret_cast<NMHDR*>(lparam)->code == TCN_SELCHANGE) { Layout(); return 0; }
        if (reinterpret_cast<NMHDR*>(lparam)->hwndFrom == app.list) {
            auto header = reinterpret_cast<NMHDR*>(lparam);
            if (header->code == LVN_GETINFOTIPW) {
                auto tip = reinterpret_cast<NMLVGETINFOTIPW*>(lparam);
                if (tip->iItem >= 0 && tip->iItem < static_cast<int>(app.files.size()) && tip->pszText && tip->cchTextMax > 0) {
                    auto name = fs::path(app.files[tip->iItem]).filename().wstring();
                    if (app.thumbnailFailed[tip->iItem]) name += app.thumbnailRegisterAttempts[tip->iItem]>=3?L" [表示エラー]":L" [読込みエラー]";
                    wcsncpy_s(tip->pszText, static_cast<size_t>(tip->cchTextMax), name.c_str(), _TRUNCATE);
                }
            } else if (header->code == LVN_ITEMCHANGING) {
                auto changed=reinterpret_cast<NMLISTVIEW*>(lparam);
                if((app.saving || app.backupBusy) && !app.transitionBypass && (changed->uChanged&LVIF_STATE) && ((changed->uNewState^changed->uOldState)&LVIS_SELECTED))return TRUE;
                app.selectionCountsDirty=true;if(!app.updatingSelection && (changed->uChanged&LVIF_STATE) && ((changed->uNewState^changed->uOldState)&LVIS_SELECTED)){
                    int target=(changed->uNewState&LVIS_SELECTED)?changed->iItem:-1;
                    if(!GuardTransition([index=changed->iItem,state=changed->uNewState]{ListView_SetItemState(app.list,index,state,LVIS_SELECTED|LVIS_FOCUSED);})){
                        app.transitionBypass=true;if(app.selected>=0)ListView_SetItemState(app.list,app.selected,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);app.transitionBypass=false;return TRUE;
                    }
                }
            } else if (header->code == LVN_ITEMCHANGED) {
                auto changed = reinterpret_cast<NMLISTVIEW*>(lparam);
                if((changed->uChanged&LVIF_STATE)&&((changed->uOldState^changed->uNewState)&LVIS_SELECTED))NoteMdbSelection(changed->iItem,changed->uNewState);
                if(!app.updatingSelection && (changed->uChanged&LVIF_STATE) && (((changed->uNewState^changed->uOldState)&LVIS_SELECTED)||(app.categoryMode&&!app.editing&&(changed->uNewState&LVIS_SELECTED)&&(changed->uNewState&LVIS_FOCUSED)&&((changed->uNewState^changed->uOldState)&LVIS_FOCUSED))))ScheduleSelectionUpdate();
            } else if(header->code==LVN_KEYDOWN){auto key=reinterpret_cast<NMLVKEYDOWN*>(lparam);if(key->wVKey==VK_RETURN)OpenBrowserItem(ListView_GetNextItem(app.list,-1,LVNI_FOCUSED));
            } else if (header->code == NM_DBLCLK) {
                int index = reinterpret_cast<NMITEMACTIVATE*>(lparam)->iItem;
                if (index >= 0 && index < static_cast<int>(app.files.size())) {
                    OpenBrowserItem(index);
                }
            }
        } return 0;
#ifdef KUNI_ENABLE_TESTS
    case WM_APP+40: perf::Probe();return 0;
#endif
    case WM_APP+3: if(!app.closing){UpdateRecordingControls();RefreshOcrUi();Counts();}return 0;
    case WM_SELECTION: if(!app.closing)FlushSelectionUpdate();return 0;
    case WM_RESULTS: if(!app.closing)Results(); return 0;
    case WM_CLOSE: {
        FlushSelectionUpdate();
        if(app.closing)return 0;
        if(!mylist::Close())return 0;
        if(!CloseCacheExchange())return 0;
        if(!CloseImageExport())return 0;
        if(!GuardTransition([window]{SendMessageW(window,WM_CLOSE,0,0);}))return 0;
        KillTimer(window, ZoomTimer);
        KillTimer(window, ThumbnailTimer);StopActivity();CancelMdbApply();app.closing=true;mylist::CloseFolderSlideshow();StopUpdateChecker();StopOcrUi();StopObservation();stage3::Shutdown();TrayShutdown();
        if (app.thumbnailWidth != app.activeThumbnailWidth) SaveSettings();
        CancelSearch();{std::lock_guard<std::mutex> lock(app.mutex);app.stopping=true;}perf::Stop();app.wake.notify_all();
        // COM teardown may call back into the UI STA. Keep it pumping until workers finish.
        while(app.activeWorkers){MsgWaitForMultipleObjectsEx(0,nullptr,20,QS_ALLINPUT,MWMO_INPUTAVAILABLE);MSG pending{};while(PeekMessageW(&pending,nullptr,0,0,PM_REMOVE)){if(pending.message!=WM_QUIT){TranslateMessage(&pending);DispatchMessageW(&pending);}}}
        if (app.worker.joinable()) app.worker.join();
        for (auto& worker : app.thumbnailWorkers) if (worker.joinable()) worker.join();
        if(app.searchWorker.joinable())app.searchWorker.join();
        app.mdb.Stop();app.disk.Stop();app.previewPixels={};app.results.clear();ReleaseBackdropMemory();
        DestroyWindow(window); return 0; }
    case WM_DESTROY: ImageList_Destroy(app.thumbs); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

std::wstring QuickHelpText(){
    auto module=GetModuleHandleW(nullptr);auto resource=FindResourceW(module,MAKEINTRESOURCEW(1900),RT_RCDATA);
    if(!resource)return L"説明文を読み込めませんでした。";
    auto data=static_cast<const char*>(LockResource(LoadResource(module,resource)));auto size=SizeofResource(module,resource);
    auto length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,data,size,nullptr,0);std::wstring text(length,L'\0');
    if(length)MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,data,size,text.data(),length);
    std::wstring output;for(auto c:text){if(c==L'\n'&&(output.empty()||output.back()!=L'\r'))output+=L'\r';output+=c;}return output;
}
namespace {
INT_PTR CALLBACK QuickHelpDialog(HWND h,UINT m,WPARAM wp,LPARAM lp){
    if(m==WM_INITDIALOG){ApplyUiFont(h);SetWindowLongPtrW(h,DWLP_USER,lp);if(lp)SetTimer(h,49,100,nullptr);SetWindowTextW(h,L"簡単な使い方");RECT area{};GetClientRect(h,&area);auto text=QuickHelpText();auto c=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",text.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,8,8,std::max(1L,area.right-16),std::max(1L,area.bottom-16),h,reinterpret_cast<HMENU>(1901),GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);SetFocus(c);SendMessageW(c,EM_SETSEL,0,0);return FALSE;}
    if(m==WM_TIMER&&wp==49){KillTimer(h,49);auto inspect=reinterpret_cast<const std::function<void(HWND)>*>(GetWindowLongPtrW(h,DWLP_USER));RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);(*inspect)(h);EndDialog(h,IDOK);return TRUE;}
    if(m==WM_SIZE){RECT r{};GetClientRect(h,&r);MoveWindow(GetDlgItem(h,1901),8,8,std::max(1L,r.right-16),std::max(1L,r.bottom-16),TRUE);return TRUE;}
    if(m==WM_CLOSE||(m==WM_COMMAND&&(LOWORD(wp)==IDCANCEL||LOWORD(wp)==IDOK))){EndDialog(h,IDCANCEL);return TRUE;}return FALSE;
}
}
void ShowQuickHelp(const std::function<void(HWND)>& inspect){struct Template{DLGTEMPLATE dialog;WORD menu,cls,title;} t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|DS_MODALFRAME|DS_CENTER,0,0,0,0,360,300},0,0,0};DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.dialog,app.window,QuickHelpDialog,inspect?reinterpret_cast<LPARAM>(&inspect):0);}

#include "GuiShell.inl"

#ifdef KUNI_ENABLE_TESTS
#include "MdbSchedulingTests.inl"
#endif
