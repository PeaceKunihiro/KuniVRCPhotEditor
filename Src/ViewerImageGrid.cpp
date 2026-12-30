#include "ViewerRuntime.h"
#include "ImageExport.h"
#include "ImageGridAppearance.h"
#include "MyList.h"
#include "Performance.h"
#include <unordered_map>
#include <windowsx.h>

HWND CreateImageGrid(HWND parent,int id,bool sharedImages){auto list=CreateWindowExW(0,WC_LISTVIEWW,L"",WS_CHILD|WS_VISIBLE|LVS_ICON|LVS_AUTOARRANGE|LVS_NOLABELWRAP|LVS_SHOWSELALWAYS|(sharedImages?LVS_SHAREIMAGELISTS:0)|WS_BORDER|WS_TABSTOP,0,0,100,100,parent,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(list,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);ListView_SetExtendedListViewStyle(list,LVS_EX_DOUBLEBUFFER|LVS_EX_INFOTIP);return list;}
void SetImageGridSpacing(HWND list,int width,bool hideNames,int extraLines) {
    HDC dc = GetDC(list);
    auto font = reinterpret_cast<HFONT>(SendMessageW(list, WM_GETFONT, 0, 0));
    auto previous = SelectObject(dc, font ? font : UiFont());
    TEXTMETRICW metrics{}; GetTextMetricsW(dc, &metrics);
    SelectObject(dc, previous); ReleaseDC(list, dc);
    int labelHeight = hideNames?0:std::max(1L, metrics.tmHeight + metrics.tmExternalLeading)*(1+extraLines);
    ListView_SetExtendedListViewStyleEx(list,LVS_EX_HIDELABELS,hideNames?LVS_EX_HIDELABELS:0);
    int gap=hideNames?2:8;
    ListView_SetIconSpacing(list,width+gap,ThumbnailHeight(width)+labelHeight+gap);
}
void UpdateThumbnailSpacing(){SetImageGridSpacing(app.list,app.activeThumbnailWidth,app.hideFileNames);}
void ArrangeImages() {
    auto font = reinterpret_cast<HFONT>(SendMessageW(app.list, WM_GETFONT, 0, 0));
    if (!font) font = static_cast<HFONT>(UiFont());
    bool all = app.imageLabelsDirty || app.imageLabelWidth != app.activeThumbnailWidth || app.imageLabelFont != font;
    if (all || !app.dirtyImageLabels.empty()) {
        HDC dc = GetDC(app.list);
        if (!dc) { app.imageLabelsDirty = true; ListView_Arrange(app.list, LVA_DEFAULT); return; }
        auto previous = SelectObject(dc, font ? font : UiFont());
        auto update = [&](int i) {
            if (i < 0 || i >= static_cast<int>(app.files.size())) return;
            auto text = fs::path(app.files[i]).filename().wstring();
            if (i < static_cast<int>(app.thumbnailFailed.size()) && app.thumbnailFailed[i]) text += app.thumbnailRegisterAttempts[i]>=3?L" [表示エラー]":L" [読込みエラー]";
            text=ImageGridLabel(dc,std::move(text),app.activeThumbnailWidth,app.hideFileNames);
            wchar_t current[512]{}; ListView_GetItemText(app.list, i, 0, current, ARRAYSIZE(current));
            if (text != current) ListView_SetItemText(app.list, i, 0, text.data());
        };
        if (all) for (int i = 0; i < static_cast<int>(app.files.size()); ++i) update(i);
        else for (int i : app.dirtyImageLabels) update(i);
        SelectObject(dc, previous); ReleaseDC(app.list, dc);
        app.imageLabelsDirty = false; app.imageLabelWidth = app.activeThumbnailWidth; app.imageLabelFont = font;
        app.dirtyImageLabels.clear();
    }
    ListView_Arrange(app.list, LVA_DEFAULT);
}
#include "ThumbnailFlow.inl"
void ResetThumbnailTracking() {
    for(auto& request:app.thumbnailRequests)if(request)request->store(true);
    app.thumbnailSignals.clear();perf::Notify();
    app.selectionCountsDirty=true;app.imageLabelsDirty = true; app.dirtyImageLabels.clear();
    app.thumbnailFailed.assign(app.files.size(), false);
    app.thumbnailDone.assign(app.files.size(), false);app.thumbnailRequests.assign(app.files.size(),nullptr);app.thumbnailRegisterAttempts.assign(app.files.size(),0);
    app.itemSlots.assign(app.files.size(), -1); app.slotOwners.clear(); app.wantedFirst = 0; app.wantedLast = -1;
    app.thumbnailKeys.assign(app.files.size(),L"");app.wantedItems.clear();
    app.visibleThumbnailCount=0;app.thumbnailBudgetLimited=false;
    for(int i=0;i<int(app.files.size());++i)if(IsFolderItem(i))app.thumbnailDone[i]=true;
}
void UpdateMdbDisplayPriority(){
    bool busy=app.folderPending||app.searching||app.sorting;
    if(app.categoryMode&&ListView_IsGroupViewEnabled(app.list)){for(int i:app.wantedItems)if(i<int(app.thumbnailRequests.size())&&app.thumbnailRequests[i])busy=true;}
    else for(int i=std::max(0,app.wantedFirst);!busy&&i<=app.wantedLast&&i<int(app.thumbnailRequests.size());++i)busy=bool(app.thumbnailRequests[i]);
    app.mdb.SetDisplayBusy(busy);
}
void CancelUnwantedThumbnails(){auto& signals=app.thumbnailSignals;signals.erase(std::remove_if(signals.begin(),signals.end(),[](auto& value){auto flag=value.second.lock();if(!flag)return true;if(flag->load()||!WantedThumbnail(value.first)){flag->store(true);if(value.first>=0&&value.first<int(app.thumbnailRequests.size())&&app.thumbnailRequests[value.first]==flag)app.thumbnailRequests[value.first].reset();return true;}return false;}),signals.end());perf::Notify();}
static void HideExcessThumbnails(){
    if(app.visibleThumbnailCount<=ThumbnailSlots)return;
    for(int& owner:app.slotOwners){
        if(owner<0||WantedThumbnail(owner))continue;
        LVITEMW item{};item.mask=LVIF_IMAGE;item.iItem=owner;item.iImage=0;
        if(!ListView_SetItem(app.list,&item))continue;
        app.itemSlots[owner]=-1;app.thumbnailDone[owner]=false;--app.loaded;owner=-1;
    }
}
void ScheduleThumbnails() {
    app.thumbnailRangeChanged=GetTickCount64();
    // A delayed size/scroll timer can fire after the temporary commit's scope has ended.
    if(app.deferThumbnails||((app.sorting||app.searching)&&app.categoryMode&&!ListView_IsGroupViewEnabled(app.list)))return;
    if (app.folderPending || app.files.empty() || app.closing) {UpdateMdbDisplayPriority();return;}
    if(app.categoryMode&&ListView_IsGroupViewEnabled(app.list)){
        bool more=false;
        app.wantedItems=MdbVisibleItems(ThumbnailSlots+1,more);
        app.visibleThumbnailCount=int(app.wantedItems.size());
        app.thumbnailBudgetLimited=app.visibleThumbnailCount>app.slotLimit;
        if(app.thumbnailBudgetLimited)app.wantedItems.resize(app.slotLimit);
        app.wantedFirst=app.wantedItems.empty()?0:app.wantedItems.front();app.wantedLast=app.wantedItems.empty()?-1:app.wantedItems.back();
        HideExcessThumbnails();
        CancelUnwantedThumbnails();std::lock_guard<std::mutex> lock(app.mutex);app.jobs.erase(std::remove_if(app.jobs.begin(),app.jobs.end(),[&](const Job& j){if(j.kind!=JobKind::Thumbnail||j.diskPrefetch)return false;if(WantedThumbnail(j.index)&&CurrentJob(j)&&OwnThumbnailRequest(j))return false;ReleaseThumbnailRequest(j,true);return true;}),app.jobs.end());
        for(int i:app.wantedItems)if(!app.thumbnailDone[i]&&!app.thumbnailRequests[i])app.jobs.push_back(ThumbnailJob(i));
        UpdateMdbDisplayPriority();app.wake.notify_all();ThumbnailCompletionStatus();return;
    }
    RECT client{}; GetClientRect(app.list, &client);
    const int count = static_cast<int>(app.files.size());
    auto boundary = [&](bool end) {
        int low = 0, high = count;
        while (low < high) {
            int mid = low + (high - low) / 2; RECT r{}; ListView_GetItemRect(app.list, mid, &r, LVIR_BOUNDS);
            if (end ? r.top <= client.bottom : r.bottom < 0) low = mid + 1; else high = mid;
        }
        return low;
    };
    int first = boundary(false), last = boundary(true) - 1;
    // Folders precede images and use the shared folder icon rather than thumbnail slots.
    while(first<=last&&IsFolderItem(first))++first;
    app.visibleThumbnailCount=std::max(0,last-first+1);
    app.thumbnailBudgetLimited=app.visibleThumbnailCount>app.slotLimit;
    // Visible items precede a small prefetch margin. Both UI slots and queued work are bounded.
    int margin = std::min(32, std::max(0, (app.slotLimit - (last - first + 1)) / 2));
    app.wantedFirst = std::max(0, first - margin);
    while(app.wantedFirst<first&&IsFolderItem(app.wantedFirst))++app.wantedFirst;
    app.wantedLast = std::min({ count - 1, last + margin, app.wantedFirst + app.slotLimit - 1 });
    if(app.visibleThumbnailCount<=ThumbnailSlots&&app.selected>=first && app.selected<=last && app.selected>app.wantedLast){app.wantedLast=app.selected;app.wantedFirst=std::max(first,app.wantedLast-app.slotLimit+1);}
    HideExcessThumbnails();
    CancelUnwantedThumbnails();std::lock_guard<std::mutex> lock(app.mutex);
    app.jobs.erase(std::remove_if(app.jobs.begin(), app.jobs.end(), [&](const Job& j) {
        if (j.kind != JobKind::Thumbnail || j.diskPrefetch) return false;
        if(WantedThumbnail(j.index)&&CurrentJob(j)&&OwnThumbnailRequest(j))return false;
        ReleaseThumbnailRequest(j,true);return true;
    }), app.jobs.end());
    auto add = [&](int index) {
        if (index < app.wantedFirst || index > app.wantedLast || IsFolderItem(index) || app.thumbnailDone[index] || app.thumbnailRequests[index]) return;
        app.jobs.push_back(ThumbnailJob(index));
    };
    add(app.selected);
    for (int i = first; i <= std::min(last, app.wantedLast); ++i) add(i);
    for (int i = app.wantedFirst; i < first; ++i) add(i);
    for (int i = last + 1; i <= app.wantedLast; ++i) add(i);
    UpdateMdbDisplayPriority();app.wake.notify_all();ThumbnailCompletionStatus();
}
size_t ImageListBytes(HIMAGELIST images) {
    IMAGEINFO info{};
    if (!ImageList_GetImageInfo(images, 0, &info)) throw std::runtime_error("ImageList info");
    auto bytes = [](HBITMAP bitmap) {
        if (!bitmap) return size_t(0); BITMAP b{};
        if (!GetObjectW(bitmap, sizeof(b), &b)) throw std::runtime_error("ImageList bitmap");
        return size_t(b.bmWidthBytes) * abs(b.bmHeight);
    };
    return bytes(info.hbmImage) + (info.hbmMask != info.hbmImage ? bytes(info.hbmMask) : 0);
}
static size_t ThumbnailCanvasBytes(int width){return size_t(width)*ThumbnailHeight(width)*4;}
static int SlotsForBudget(size_t budget,int width){
    const auto tiles=budget/3/ThumbnailCanvasBytes(width);
    return int(std::min<size_t>(ThumbnailSlots,tiles>5?tiles-5:0));
}
void CheckMemoryWarning(){
    if(app.memoryWarningShown||app.suppressMemoryWarning||app.closing)return;
    const auto now=GetTickCount64();
    if(!mylist::MemoryBudgetLow()) {app.lowMemorySince=0;return;}
    if(!app.lowMemorySince)app.lowMemorySince=now;
    if(now-app.lowMemorySince<1000||now-app.thumbnailRangeChanged<500||app.sizingWindow||
       app.draggingSplitter||app.folderPending||app.sorting||app.searching||app.saving||
       !IsWindowEnabled(app.window)||IsIconic(app.window))return;
    HWND owner=GetForegroundWindow();DWORD pid=0;GetWindowThreadProcessId(owner,&pid);
    if(pid!=GetCurrentProcessId()||!IsWindowEnabled(owner))return;
    const auto count=std::min(app.visibleThumbnailCount,ThumbnailSlots);
    const auto bytes=3*ThumbnailCanvasBytes(app.activeThumbnailWidth)*(count+5);
    const int minimumMB=app.thumbnailBudgetLimited?int((bytes+999999)/1000000):0;
    mylist::EnsureMemory(owner,0,{},minimumMB);
}
HIMAGELIST CreateThumbnailsForBudget(int width,int mb,int& slots,size_t& retained){
    const size_t budget=size_t(mb)*1000000;
    slots=SlotsForBudget(budget,width);
    MEMORYSTATUSEX memory{sizeof(memory)};
    if(!slots||!GlobalMemoryStatusEx(&memory) ||
       (size_t(slots)+1)*ThumbnailCanvasBytes(width)>std::min(memory.ullAvailPhys,memory.ullAvailPageFile))return nullptr;
    auto images = ImageList_Create(width, ThumbnailHeight(width), ILC_COLOR32|(HasBackdrop()?ILC_MASK:0), slots + 1, 1);
    auto placeholder = Thumbnail({}, width);
    auto emptyMask=EmptyThumbnailMask(placeholder);
    bool ok = images && placeholder && ImageList_Add(images, placeholder, emptyMask) == 0 && ImageList_SetImageCount(images, slots + 1);
    if(emptyMask)DeleteObject(emptyMask);
    if (placeholder) DeleteObject(placeholder);
    try { if (ok) { retained = ImageListBytes(images); ok = retained < budget; } } catch (...) { ok = false; }
    if (!ok) { if (images) ImageList_Destroy(images); return nullptr; }
    return images;
}
HIMAGELIST CreateThumbnails(int width,int& slots,size_t& retained){
    return CreateThumbnailsForBudget(width,app.cacheMB,slots,retained);
}
void ApplyThumbnailSize(bool force,int newBudgetMB) {
    KillTimer(app.window, ZoomTimer);
    if (!force && app.thumbnailWidth == app.activeThumbnailWidth) { SaveSettings(); return; }
    int slots=0;size_t retained=0;
    auto images=CreateThumbnailsForBudget(app.thumbnailWidth,newBudgetMB?newBudgetMB:app.cacheMB,slots,retained);
    if (!images) {
        app.thumbnailWidth = app.activeThumbnailWidth;
        Counts(newBudgetMB?L"表示用メモリを確保できませんでした。以前の上限で表示を続けます。":L"サムネイルサイズを変更できませんでした。");
        return;
    }
    if(newBudgetMB){
        const int previous=app.cacheMB;
        app.cacheMB=newBudgetMB;
        if(!SaveSettings(false)){
            app.cacheMB=previous;ImageList_Destroy(images);
            MessageBoxW(app.window,L"メモリ上限を保存できませんでした。以前の設定で表示を続けます。",L"設定保存エラー",MB_OK|MB_ICONWARNING);
            return;
        }
    }
    InstallThumbnails(images,slots,retained);
    if(!newBudgetMB)SaveSettings();
    Counts(L"サムネイル幅: " + std::to_wstring(app.activeThumbnailWidth) + L"px");
}
void InstallThumbnails(HIMAGELIST images,int slots,size_t retained) {
    KillTimer(app.window,ZoomTimer);
    ++app.thumbnailGeneration; app.currentThumbnailGeneration = app.thumbnailGeneration;
    { std::lock_guard<std::mutex> lock(app.mutex); app.jobs.erase(std::remove_if(app.jobs.begin(), app.jobs.end(), [](auto& j) { return j.kind == JobKind::Thumbnail; }), app.jobs.end()); }
    app.activeThumbnailWidth = app.thumbnailWidth;
    auto previous = ListView_SetImageList(app.list, images, LVSIL_NORMAL); app.thumbs = images;
    if (previous) ImageList_Destroy(previous);
    app.slotLimit = slots; app.imageBytes = retained;
    mylist::UpdateRamBudget(uint64_t(app.cacheMB)*1000000,retained,app.memoryCache);
    UpdateThumbnailSpacing();
    app.loaded = 0; ResetThumbnailTracking();
    SendMessageW(app.list, WM_SETREDRAW, FALSE, 0);
    for (int i = 0; i < static_cast<int>(app.files.size()); ++i) {
        LVITEMW item{}; item.mask = LVIF_IMAGE; item.iItem = i; item.iImage = 0; ListView_SetItem(app.list, &item);
        auto name = fs::path(app.files[i]).filename().wstring(); ListView_SetItemText(app.list, i, 0, name.data());
    }
    SendMessageW(app.list, WM_SETREDRAW, TRUE, 0); ArrangeImages(); InvalidateRect(app.list, nullptr, TRUE);
    ScheduleThumbnails();
}
int WheelThumbnailWidth(int width, int& remainder, int delta) {
    remainder += delta;
    while (abs(remainder) >= WHEEL_DELTA) {
        int direction = remainder > 0 ? 1 : -1;
        remainder -= direction * WHEEL_DELTA;
        width = std::clamp(width + direction * ThumbnailStep, ThumbnailMin, ThumbnailMax);
    }
    return width;
}
LRESULT CALLBACK ImagesProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR) {
    if(MdbGroupInput(window,message,wparam,lparam))return 0;
    if(message==WM_RBUTTONDOWN||message==WM_RBUTTONDBLCLK){LVHITTESTINFO hit{};hit.pt={GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};int index=ListView_HitTest(window,&hit);if(index<0){SetFocus(window);return 0;}if(ListView_GetItemState(window,index,LVIS_SELECTED)&LVIS_SELECTED){SetFocus(window);if(!app.saving&&!app.backupBusy){ListView_SetItemState(window,index,LVIS_FOCUSED,LVIS_FOCUSED);if(!app.editing)ScheduleSelectionUpdate();}return 0;}}
    if(message==WM_CONTEXTMENU){if(lparam==LPARAM(-1)){POINT point{8,8};int index=ListView_GetNextItem(window,-1,LVNI_FOCUSED);RECT item{};if(index>=0&&ListView_GetItemRect(window,index,&item,LVIR_BOUNDS))point={item.left,item.bottom};ClientToScreen(window,&point);ShowImageContextMenu(point);}return 0;}
    LRESULT tooltipResult=0;if(MdbHeaderTooltip(window,message,lparam,tooltipResult))return tooltipResult;
    if(message==WM_XBUTTONUP){NavigateHistory(GET_XBUTTON_WPARAM(wparam)==XBUTTON1?-1:1);return TRUE;}
    if (message == WM_SETFONT) app.imageLabelsDirty = true;
    if(ImageGridWheel(message,wparam))return 0;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, ImagesProc, id);
    BeginMdbInput(window,message,wparam,lparam);
    auto result = DefSubclassProc(window, message, wparam, lparam);
    EndMdbInput(window,message);
    if(message==WM_RBUTTONUP){POINT point{GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};ClientToScreen(window,&point);ShowImageContextMenu(point);}
    if (message == WM_MOUSEWHEEL || message == WM_VSCROLL || message == WM_HSCROLL || message == WM_KEYDOWN || message == WM_SIZE)
        SetTimer(app.window, ThumbnailTimer, 30, nullptr);
    return result;
}

void CommitDisplay(std::vector<std::wstring> files,const std::wstring& preserve,bool keepView,bool reuseThumbnails,int sortedMode){
    CaptureCategoryState();
    if(app.categoryMode&&app.mdbEnabled&&!app.categoryCommitting&&!files.empty()){
        // Preserve the existing transition/selection behavior without decoding the temporary flat list.
        {struct Guard{bool committing=app.categoryCommitting,deferred=app.deferThumbnails;Guard(){app.categoryCommitting=true;app.deferThumbnails=true;}~Guard(){app.categoryCommitting=committing;app.deferThumbnails=deferred;}} guard;
         app.mdbRows.clear();CommitDisplay(files,preserve,false,true);}
        app.restoreSelection=SelectedFiles();StartCategory(files,preserve,sortedMode);return;
    }
    if(!app.categoryCommitting)app.mdbRows.clear();app.mdbSelectionChanges.clear();
    files.erase(std::remove_if(files.begin(),files.end(),[](auto& path){return app.folderItems.count(path)||!ShowImage(path);}),files.end());
    if(!app.mylistView&&!app.folder.empty())files.insert(files.begin(),app.directories.begin(),app.directories.end());
    std::wstring anchor;
    int anchorY=0;
    std::unordered_multimap<std::wstring,std::pair<int,std::wstring>> retained;
    size_t slotCount=0;
    if(keepView){
        RECT client{};GetClientRect(app.list,&client);
        int closest=INT_MAX;
        for(int i=ListView_GetNextItem(app.list,-1,LVNI_VISIBLEONLY);i>=0&&i<int(app.files.size());i=ListView_GetNextItem(app.list,i,LVNI_VISIBLEONLY)){
            RECT bounds{},intersection{};
            if(!ListView_GetItemRect(app.list,i,&bounds,LVIR_BOUNDS)||!IntersectRect(&intersection,&client,&bounds)||bounds.top>=closest)continue;
            closest=bounds.top;anchor=app.files[i];anchorY=bounds.top;
        }
    }
    if(keepView||reuseThumbnails){
        slotCount=app.slotOwners.size();
        for(int slot=0;slot<int(slotCount);++slot){
            int owner=app.slotOwners[slot];
            if(owner<0||owner>=int(app.files.size())||!app.thumbnailDone[owner]||app.thumbnailFailed[owner]||app.thumbnailKeys[owner].empty())continue;
            try{if(app.thumbnailKeys[owner]==ThumbnailCache::Key(app.files[owner]))retained.emplace(app.files[owner],std::make_pair(slot,app.thumbnailKeys[owner]));}catch(...){} // Changed/missing sources must be requested again.
        }
    }
    ++app.thumbnailGeneration;app.currentThumbnailGeneration=app.thumbnailGeneration;
    app.updatingSelection=true;
    if(keepView)SendMessageW(app.list,WM_SETREDRAW,FALSE,0);
    ListView_EnableGroupView(app.list,FALSE);ListView_RemoveAllGroups(app.list);ListView_DeleteAllItems(app.list);Select(-1);app.files=std::move(files);app.loaded=0;ResetThumbnailTracking();
    if(keepView||reuseThumbnails)app.slotOwners.resize(slotCount,-1);
    auto placeholder=Thumbnail({},app.activeThumbnailWidth);ImageList_Replace(app.thumbs,0,placeholder,nullptr);DeleteObject(placeholder);
    int selected=-1;SendMessageW(app.list,WM_SETREDRAW,FALSE,0);
    int anchorIndex=-1;
    for(int i=0;i<static_cast<int>(app.files.size());++i){
        const auto& path=app.files[i];
        auto name=fs::path(path).filename().wstring();
        auto saved=retained.find(path);
        LVITEMW item{};item.mask=LVIF_TEXT|LVIF_IMAGE;item.iItem=i;item.iImage=saved==retained.end()?0:saved->second.first+1;item.pszText=name.data();
        if(ListView_InsertItem(app.list,&item)>=0&&saved!=retained.end()){
            int slot=saved->second.first;app.itemSlots[i]=slot;app.slotOwners[slot]=i;
            app.thumbnailKeys[i]=std::move(saved->second.second);app.thumbnailDone[i]=true;++app.loaded;
            retained.erase(saved);
        }
        if(Same(path,preserve))selected=i;
        if(anchorIndex<0&&!anchor.empty()&&path==anchor)anchorIndex=i;
    }
    SetupMdbGroups();SendMessageW(app.list,WM_SETREDRAW,TRUE,0);ArrangeImages();InvalidateRect(app.list,nullptr,TRUE);Counts(app.files.empty()?L"該当する画像がありません":L"サムネイル読込み中");if(selected>=0){ListView_SetItemState(app.list,selected,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);if(!keepView&&!app.categoryMode)ListView_EnsureVisible(app.list,selected,FALSE);}if(!app.restoreSelection.empty()){auto restore=std::move(app.restoreSelection);app.restoreSelection.clear();app.updatingSelection=true;int focus=-1;auto key=[](std::wstring path){if(!path.empty())CharLowerBuffW(path.data(),static_cast<DWORD>(path.size()));return path;};std::unordered_set<std::wstring> selectedPaths;for(auto& path:restore)selectedPaths.insert(key(path));for(int i=0;i<static_cast<int>(app.files.size());++i)if(selectedPaths.count(key(app.files[i]))){ListView_SetItemState(app.list,i,LVIS_SELECTED,LVIS_SELECTED);if(focus<0||Same(app.files[i],preserve))focus=i;}app.updatingSelection=false;if(focus>=0){ListView_SetItemState(app.list,focus,LVIS_FOCUSED,LVIS_FOCUSED);ListView_SetSelectionMark(app.list,focus);Select(focus,false);}}app.updatingSelection=false;app.mdbSelectionChanges.clear();app.selectionPending=false;app.selectionCountsDirty=true;
    if(anchorIndex>=0){
        ListView_EnsureVisible(app.list,anchorIndex,FALSE);
        RECT bounds{};
        if(ListView_GetItemRect(app.list,anchorIndex,&bounds,LVIR_BOUNDS))ListView_Scroll(app.list,0,bounds.top-anchorY);
    }
    int focus=ListView_GetNextItem(app.list,-1,LVNI_FOCUSED);if(focus>=0&&app.selected!=focus)Select(focus,false);ScheduleThumbnails();
}

namespace {
INT_PTR CALLBACK CacheDialog(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_INITDIALOG) {ApplyUiFont(dialog);
        SetWindowLongPtrW(dialog, DWLP_USER, lparam); SetWindowTextW(dialog, L"画像サムネイルキャッシュ上限");
        auto child = [&](const wchar_t* type, const wchar_t* text, DWORD style, int x, int y, int width, int height, int id) {
            auto control = CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style, x, y, width, height, dialog, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE); return control;
        };
        child(L"STATIC", L"上限（MB、16〜2147の整数）", 0, 12, 12, 350, 24, 0);
        child(L"EDIT", std::to_wstring(*reinterpret_cast<int*>(lparam)).c_str(), WS_BORDER | WS_TABSTOP | ES_NUMBER, 12, 40, 140, 26, 100);
        child(L"STATIC", L"一覧とメモリキャッシュのサムネイル保持分が対象です。", 0, 12, 74, 420, 24, 0);
        child(L"BUTTON", L"OK", WS_TABSTOP | BS_DEFPUSHBUTTON, 200, 112, 80, 26, IDOK);
        child(L"BUTTON", L"キャンセル", WS_TABSTOP, 290, 112, 100, 26, IDCANCEL);
        ScaleUiDialog(dialog);SendDlgItemMessageW(dialog, 100, EM_SETLIMITTEXT, 4, 0); SetFocus(GetDlgItem(dialog, 100)); SendDlgItemMessageW(dialog, 100, EM_SETSEL, 0, -1); return FALSE;
    }
    if (message == WM_COMMAND && LOWORD(wparam) == IDOK) {
        auto text = Text(GetDlgItem(dialog, 100));
        int value = 0;
        if (!ParseCacheLimitInput(text, value)) {
            MessageBoxW(dialog, L"16〜2147MBの整数を入力してください。", L"入力エラー", MB_OK | MB_ICONWARNING); return TRUE;
        }
        *reinterpret_cast<int*>(GetWindowLongPtrW(dialog, DWLP_USER)) = value; EndDialog(dialog, IDOK); return TRUE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wparam) == IDCANCEL)) { EndDialog(dialog, IDCANCEL); return TRUE; }
    return FALSE;
}
}

void ChangeCacheLimit(int mb) {
    if (mb < 16 || mb > ThumbnailMemoryMaxMB || mb == app.cacheMB) return;
    ApplyThumbnailSize(true,mb);
    if(app.cacheMB==mb)Counts(L"画像サムネイルキャッシュ上限: " + std::to_wstring(mb) + L" MB");
}
#ifdef KUNI_ENABLE_TESTS
#include "Tests/ThumbnailLimitTests.inl"
#endif

INT_PTR ShowCacheLimitDialog(int& mb) {
    struct { DLGTEMPLATE dialog; WORD menu, windowClass, title; } resource{};
    resource.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER;
    resource.dialog.cx = 240; resource.dialog.cy = 96;
    return DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &resource.dialog, app.window, CacheDialog, reinterpret_cast<LPARAM>(&mb));
}

#ifdef KUNI_ENABLE_TESTS
#include "Tests/DisplayReuseTests.inl"
#endif
