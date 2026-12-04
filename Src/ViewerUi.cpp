#include "ViewerRuntime.h"
#include "SelfUpdate.h"
#include "CacheExchange.h"
#include "MyList.h"
#include "Performance.h"
namespace perf {void Probe();}
void ReleaseBackdropMemory();
#include "ImageDecode.h"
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
#include <regex>
State app;
namespace {
std::vector<SummaryLink> activeLinks;
struct PageButton { HWND window{}; SummaryLink target; bool active=false; };
std::vector<PageButton> pageButtons;
void FormatLinks(){
    app.simpleLayoutDirty=true;
    activeLinks=app.idLinks?SummaryLinks(app.summary):std::vector<SummaryLink>{};
    for(int field:{6,8,9}){auto h=app.simpleValues[field];CHARRANGE selection{};SendMessageW(h,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));CHARRANGE all{0,-1};SendMessageW(h,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&all));CHARFORMAT2W format{};format.cbSize=sizeof(format);format.dwMask=CFM_LINK|CFM_COLOR|CFM_UNDERLINE;format.crTextColor=ThemeForeground();SendMessageW(h,EM_SETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
        bool buttons=std::any_of(activeLinks.begin(),activeLinks.end(),[&](auto& link){return link.field==field;});PARAFORMAT2 paragraph{};paragraph.cbSize=sizeof(paragraph);paragraph.dwMask=PFM_LINESPACING;paragraph.bLineSpacingRule=buttons?4:0;auto dc=GetDC(h);paragraph.dyLineSpacing=buttons?MulDiv(std::max(22,UiScale(20)+2),1440,GetDeviceCaps(dc,LOGPIXELSY)):0;ReleaseDC(h,dc);SendMessageW(h,EM_SETPARAFORMAT,0,reinterpret_cast<LPARAM>(&paragraph));SendMessageW(h,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&selection));SendMessageW(h,EM_SETBKGNDCOLOR,0,ThemeBackground());
    }
}
LRESULT CALLBACK PageButtonProc(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){
    if(message==WM_GETDLGCODE){auto flags=DefSubclassProc(window,message,wp,lp);auto key=reinterpret_cast<MSG*>(lp);return key&&key->wParam==VK_RETURN?flags|DLGC_WANTMESSAGE:flags;}
    if(message==WM_KEYDOWN&&wp==VK_RETURN){if(!(lp&(1LL<<30)))SendMessageW(window,BM_CLICK,0,0);return 0;}
    if(message==WM_KEYUP&&wp==VK_RETURN)return 0;
    if(message==WM_MOUSEWHEEL)return SendMessageW(app.simple,message,wp,lp);
    if(message==WM_NCDESTROY)RemoveWindowSubclass(window,PageButtonProc,id);
    return DefSubclassProc(window,message,wp,lp);
}
void PlacePageButtons(){
    RECT area{};GetClientRect(app.simple,&area);if(app.side){RECT clip{};GetClientRect(app.side,&clip);MapWindowPoints(app.side,app.simple,reinterpret_cast<POINT*>(&clip),2);IntersectRect(&area,&area,&clip);}size_t used=0;
    for(auto& link:activeLinks){auto value=app.simpleValues[link.field];RECT rect{};GetWindowRect(value,&rect);MapWindowPoints(nullptr,app.simple,reinterpret_cast<POINT*>(&rect),2);POINTL point{};SendMessageW(value,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),link.first);// Rich Edit exact line spacing adds leading above the glyphs.
        int top=rect.top+point.y+2;if(top+UiScale(20)<=area.top||top>=area.bottom)continue;
        if(used==pageButtons.size())pageButtons.push_back({});auto& button=pageButtons[used];
        if(!IsWindow(button.window)){button.window=CreateWindowExW(0,L"BUTTON",L"↗",WS_CHILD|WS_TABSTOP|BS_PUSHBUTTON,0,0,24,20,app.simple,reinterpret_cast<HMENU>(4000+used),GetModuleHandleW(nullptr),nullptr);SendMessageW(button.window,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);SetWindowSubclass(button.window,PageButtonProc,17,0);}
        if(GetFocus()==button.window&&button.target.url!=link.url)SetFocus(app.simpleValues[button.target.field]);button.target=link;button.active=true;MoveWindow(button.window,rect.left-UiScale(28),top,UiScale(24),UiScale(20),FALSE);ShowWindow(button.window,SW_SHOWNA);SetWindowPos(button.window,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);++used;
    }
    for(size_t i=used;i<pageButtons.size();++i){auto& button=pageButtons[i];if(GetFocus()==button.window)SetFocus(app.simpleValues[button.target.field]);button.active=false;ShowWindow(button.window,SW_HIDE);}
}
void OpenPageButton(HWND window){if(!app.idLinks)return;for(auto& button:pageButtons)if(button.window==window&&button.active&&IsWindowVisible(window)){if(app.summaryLinkLauncher)app.summaryLinkLauncher(button.target.url);else ShellExecuteW(app.window,L"open",button.target.url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);return;}}

}
void RefreshSummaryLinks(){FormatLinks();LayoutSimple();}
std::vector<SummaryLink> SummaryLinks(const PhotoSummary& summary){
    std::vector<SummaryLink> links;auto normalized=[](const std::wstring& text){std::wstring result;for(size_t i=0;i<text.size();++i){if(text[i]==L'\r'&&i+1<text.size()&&text[i+1]==L'\n')++i;result+=text[i]==L'\n'?L'\r':text[i];}return result;};
    static const std::wregex worldPattern(LR"(^wrld_[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$)"),userPattern(LR"(^usr_[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$)");
    auto url=[](const std::wstring& id,const std::wregex& pattern,const std::wstring& page){return std::regex_match(id,pattern)?L"https://vrchat.com/home/"+page+L"/"+id:L"";};
    auto add=[&](int field,size_t first,const std::wstring& text,const std::wstring& target){if(!target.empty())links.push_back({field,static_cast<long>(first),static_cast<long>(first+text.size()),target});};
    auto world=summary.values[6];add(6,0,world,url(world,worldPattern,L"world"));
    auto tags=normalized(summary.values[8]);std::wistringstream lines(tags);std::wstring line;size_t offset=0;while(std::getline(lines,line,L'\r')){const std::wstring prefix=L"【グループID】";if(line.find(prefix)==0){auto id=line.substr(prefix.size());add(8,offset+prefix.size(),id,GroupUrl(id));}offset+=line.size()+1;}
    auto members=normalized(summary.values[9]);size_t at=summary.memberOffset;for(auto& person:summary.people){auto name=normalized(person.name);if(members.compare(at,name.size(),name)!=0)break;add(9,at,name,url(person.id,userPattern,L"user"));at+=name.size()+1;}
    return links;
}
void ShowSummary(const PhotoSummary& summary, const std::wstring& message) {
    app.summary = summary; app.simpleScroll = 0;
    for (size_t i = 0; i < summary.values.size(); ++i) SetWindowTextW(app.simpleValues[i], summary.values[i].c_str());
    SetWindowTextW(app.simpleNote, (message + summary.notes).c_str()); FormatLinks();LayoutSimple();
}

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
    auto management=mylist::ManagementStatus();if(!management.empty()){SetWindowTextW(app.status,management.c_str());return;}
    auto text=app.activityText.empty()?message:std::wstring(1,L"◐◓◑◒"[app.activityFrame%4])+L" "+app.activityText;
    auto monitor=stage3::MonitorStatus();if(!monitor.empty())text+=L" | Stage3: "+monitor;SetWindowTextW(app.status,text.c_str());
}
void SetActivity(const std::wstring& text){app.activityText=text;SetTimer(app.window,ActivityTimer,150,nullptr);Status(text);SetWindowTextW(app.editStatus,text.c_str());}
void StopActivity(){app.activityText.clear();KillTimer(app.window,ActivityTimer);Counts();}
void Counts(const std::wstring& message) {
    auto images=app.files.size()>=app.directories.size()?app.files.size()-app.directories.size():0;auto distinct=app.categoryMode?VisibleImages().size():images;auto selectedImages=SelectedImageCount();auto selectedFolders=app.selectedFolderCount;
    Status(std::to_wstring(distinct)+(app.categoryMode?L"画像（延べ"+std::to_wstring(images)+L"）":L"")+L" / "+std::to_wstring(app.allFiles.size())+L" 画像 | "+std::to_wstring(app.directories.size())+L" フォルダー | 選択: "+std::to_wstring(selectedImages)+L"画像 / "+std::to_wstring(selectedFolders)+L"フォルダー | "+message);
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
int ReadThumbnailWidth(const JsonObject& object) {
    auto number = object.GetNamedNumber(L"thumbnailWidth", 128);
    if (!std::isfinite(number) || number < ThumbnailMin || number > ThumbnailMax || std::fmod(number - ThumbnailMin, ThumbnailStep) != 0)
        throw std::runtime_error("thumbnail width");
    return static_cast<int>(number);
}
void LoadSettings() {
    wchar_t executable[32768]; GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
    app.settings = fs::path(executable).parent_path() / L"settings.json";
    try {
        int argumentCount=0;
        auto arguments=CommandLineToArgvW(GetCommandLineW(),&argumentCount);
        bool migrate=arguments&&(argumentCount<2||wcsncmp(arguments[1],L"--",2)!=0||wcscmp(arguments[1],L"--updated")==0);
        if(arguments)LocalFree(arguments);
        if(migrate){app.settings=SettingsDataFile(fs::path(executable).parent_path());ImportLegacySettings(fs::path(executable).parent_path());}
        else if(fs::exists(fs::path(executable).parent_path()/L"Data"/L"settings.json"))app.settings=fs::path(executable).parent_path()/L"Data"/L"settings.json";
        std::optional<std::string> json;
        if(fs::exists(app.settings)){
            if(fs::file_size(app.settings)>1024*1024)throw std::runtime_error("settings size");
            std::ifstream input(app.settings,std::ios::binary);if(!input)throw std::runtime_error("read");
            json=std::string((std::istreambuf_iterator<char>(input)),{});
        }
        auto settings=InitialViewerSettings(json,DetectWindowsDarkTheme);app.fontName=settings.fontName;app.fontPt=settings.fontPt;app.backgroundPath=settings.backgroundPath;app.backgroundCopies=settings.backgroundCopies;app.backgroundThemes=settings.backgroundThemes;
        app.hideFileNames=settings.hideFileNames;app.updateAttemptUtc=settings.updateAttemptUtc;app.updateSuccessUtc=settings.updateSuccessUtc;app.showBackupImages=settings.showBackupImages;app.navigation=std::move(settings.navigation);app.navigationIndex=settings.navigationIndex;app.idLinks=settings.idLinks;app.sortMode=settings.sortMode;app.mdbEnabled=settings.mdbEnabled;app.mdbMode=settings.mdbMode;app.mdbCapacityMB=settings.mdbCapacityMB;app.categoryMode=settings.categoryMode;app.last = settings.last; app.layout = settings.layout; app.recent = std::move(settings.history);
        app.thumbnailWidth = app.activeThumbnailWidth = settings.thumbnailWidth;
        app.autoBackup=settings.autoBackup;app.backupLimit=settings.backupLimit;app.darkTheme=settings.darkTheme;app.metadataSearch=settings.metadataSearch;
        app.autoThumbnails=settings.autoThumbnails;app.sideWidth=settings.sideWidth;app.sideHeight=settings.sideHeight;app.manualThumbnailWidth=settings.thumbnailWidth;
        app.residentMode=settings.residentMode;app.residentOcr=settings.residentOcr;app.reuseThumbnailNames=settings.reuseThumbnailNames;app.diskCache=settings.diskCache;app.bookmarkCache=settings.bookmarkCache;app.diskCacheMiB=settings.diskCacheMiB;app.diskCacheMinutes=settings.diskCacheMinutes;app.diskCacheVisits=settings.diskCacheVisits;
        app.performanceMode=settings.performanceMode;
        app.observationAuto=settings.observationAuto;app.observationAutoFrequency=settings.observationAutoFrequency;app.observationColors=settings.observationColors;app.observationWrap=settings.observationWrap;app.observationMB=settings.observationMB;app.memoryCache=settings.memoryCache; app.cacheMB = settings.cacheMB; app.saveHistory = settings.saveHistory; app.bookmarks = std::move(settings.bookmarks);
    } catch (...) {
        app.settingsProtected = true;
        app.settingsError = L"設定の読込みに失敗しました。元のsettings.jsonを保全し、今回は設定を保存しません。";
    }
}
bool SaveSettings(bool notify) {
    if (app.settingsProtected) return false;
    try {
        ViewerSettings settings;settings.fontName=app.fontName;settings.fontPt=app.fontPt;settings.backgroundPath=app.backgroundPath;settings.backgroundCopies=app.backgroundCopies;settings.backgroundThemes=app.backgroundThemes;settings.hideFileNames=app.hideFileNames;settings.updateAttemptUtc=app.updateAttemptUtc;settings.updateSuccessUtc=app.updateSuccessUtc;settings.showBackupImages=app.showBackupImages;settings.navigation=app.navigation;settings.navigationIndex=app.navigationIndex;settings.idLinks=app.idLinks;settings.sortMode=app.sortMode;settings.mdbEnabled=app.mdbEnabled;settings.mdbMode=app.mdbMode;settings.mdbCapacityMB=app.mdbCapacityMB;settings.categoryMode=app.categoryMode;
        settings.autoThumbnails=app.autoThumbnails;settings.sideWidth=app.sideWidth;settings.sideHeight=app.sideHeight;
        settings.performanceMode=app.performanceMode;
        settings.thumbnailWidth = std::clamp((( (app.autoThumbnails?app.manualThumbnailWidth:app.thumbnailWidth)+16)/32)*32,ThumbnailMin,ThumbnailMax); settings.observationAuto=app.observationAuto;settings.observationAutoFrequency=app.observationAutoFrequency;settings.observationColors=app.observationColors;settings.observationWrap=app.observationWrap;settings.observationMB=app.observationMB;settings.memoryCache=app.memoryCache; settings.cacheMB = app.cacheMB; settings.saveHistory = app.saveHistory;
        settings.residentMode=app.residentMode;settings.residentOcr=app.residentOcr;settings.reuseThumbnailNames=app.reuseThumbnailNames.load();settings.diskCache=app.diskCache;settings.bookmarkCache=app.bookmarkCache;settings.diskCacheMiB=app.diskCacheMiB;settings.diskCacheMinutes=app.diskCacheMinutes;settings.diskCacheVisits=app.diskCacheVisits;
        settings.autoBackup=app.autoBackup;settings.backupLimit=app.backupLimit;settings.darkTheme=app.darkTheme;settings.metadataSearch=app.metadataSearch;
        settings.last = app.last; settings.layout = app.layout; settings.history = app.recent; settings.bookmarks = app.bookmarks;
        auto bytes = SerializeViewerSettings(settings);
        WriteViewerSettingsFile(app.settings,bytes);
        return true;
    } catch (...) {
        if(notify)MessageBoxW(app.window, L"設定ファイルへ保存できませんでした。保存先・アクセス権を確認してください。", L"設定保存エラー", MB_OK | MB_ICONWARNING);
        return false;
    }
}

Pixels Decode(IWICImagingFactory* factory, IWICBitmapFrameDecode* frame, UINT maxWidth, UINT maxHeight) {
    image::Request request;request.width=maxWidth;request.height=maxHeight;return image::FromWicFrame(factory,frame,request);
}
void Metadata(IWICMetadataQueryReader* reader, const std::wstring& prefix, std::wstring& output, int depth, int& count, bool& unsupported, bool& failed) {
    if (depth > 24 || count > 20000) { unsupported = true; return; }
    ComPtr<IEnumString> names;
    if (FAILED(reader->GetEnumerator(&names))) { failed = true; return; }
    LPOLESTR name = nullptr; ULONG fetched = 0;
    HRESULT next;
    while ((next = names->Next(1, &name, &fetched)) == S_OK) {
        std::wstring tag(name); CoTaskMemFree(name); name = nullptr;
        PROPVARIANT value; PropVariantInit(&value);
        auto hr = reader->GetMetadataByName(tag.c_str(), &value);
        if (FAILED(hr)) { failed = true; PropVariantClear(&value); continue; }
        if (value.vt == VT_UNKNOWN && value.punkVal) {
            ComPtr<IWICMetadataQueryReader> child;
            if (SUCCEEDED(value.punkVal->QueryInterface(IID_PPV_ARGS(&child)))) Metadata(child.Get(), prefix + tag, output, depth + 1, count, unsupported, failed);
            else unsupported = true;
        } else {
            // Binary blobs are deliberately not interpreted as text.
            if (value.vt == VT_BLOB || value.vt == (VT_VECTOR | VT_UI1)) unsupported = true;
            else {
                PWSTR string = nullptr;
                if (SUCCEEDED(PropVariantToStringAlloc(value, &string))) {
                    output += prefix + tag + L"\r\n" + string + L"\r\n\r\n"; CoTaskMemFree(string); ++count;
                } else unsupported = true;
            }
        }
        PropVariantClear(&value);
        if (count > 20000) { unsupported = true; break; }
    }
    if (FAILED(next)) failed = true;
}
std::wstring Info(IWICBitmapDecoder* decoder, IWICBitmapFrameDecode* frame, const std::wstring& path) {
    UINT width = 0, height = 0; frame->GetSize(&width, &height);
    GUID format{}; decoder->GetContainerFormat(&format);
    std::wstring type = format == GUID_ContainerFormatPng ? L"PNG" : format == GUID_ContainerFormatJpeg ? L"JPEG" : L"その他";
    std::wstring output = L"ファイル名: " + fs::path(path).filename().wstring() + L"\r\nフルパス: " + path + L"\r\n形式: " + type +
        L"\r\nサイズ: " + std::to_wstring(fs::file_size(path)) + L" bytes\r\n画像: " + std::to_wstring(width) + L" × " + std::to_wstring(height);
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes)) {
        FILETIME local{}; SYSTEMTIME time{};
        if (FileTimeToLocalFileTime(&attributes.ftLastWriteTime, &local) && FileTimeToSystemTime(&local, &time)) {
            wchar_t date[64]; swprintf_s(date, L"\r\nファイル更新日時: %04u-%02u-%02u %02u:%02u:%02u", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond); output += date;
        }
    }
    output += L"\r\n\r\nメタデータ（WICで取得できたタグ）\r\n\r\n";
    int count = 0; bool unsupported = false, failed = false;
    ComPtr<IWICMetadataQueryReader> reader;
    auto hr = frame->GetMetadataQueryReader(&reader);
    if (SUCCEEDED(hr)) Metadata(reader.Get(), L"", output, 0, count, unsupported, failed);
    else if (hr != WINCODEC_ERR_UNSUPPORTEDOPERATION) failed = true;
    if (!count && !failed) output += L"WICで取得できるメタデータなし\r\n";
    if (failed) output += L"メタデータ読込みエラー（一部または全部）\r\n";
    if (unsupported) output += L"未対応データがあります。\r\n";
    output += L"\r\nこの版のメタデータ対応は暫定です。PNG圧縮テキスト・独自XMP等の完全対応は検証中です。";
    return output;
}
void Queue(Job job, bool priority) {
    if(job.kind==0||job.kind==6)job.sortMode=app.sortMode;
    if(job.kind==2){job.previewImage=SidePreviewEnabled();try{job.sourceKey=ThumbnailCache::Key(job.path);}catch(...){}}
    { std::lock_guard<std::mutex> lock(app.mutex); if (priority) app.jobs.push_front(std::move(job)); else app.jobs.push_back(std::move(job)); }
    app.wake.notify_all();
}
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
        auto fits = [&](const std::wstring& text) { SIZE size{}; GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size); return size.cx <= app.activeThumbnailWidth; };
        auto update = [&](int i) {
            if (i < 0 || i >= static_cast<int>(app.files.size())) return;
            auto text = fs::path(app.files[i]).filename().wstring();
            if (i < static_cast<int>(app.thumbnailFailed.size()) && app.thumbnailFailed[i]) text += L" [読込みエラー]";
            if (!app.hideFileNames && !fits(text)) {
                while (!text.empty() && !fits(text + L"…")) {
                    text.pop_back();
                    if (!text.empty() && text.back() >= 0xD800 && text.back() <= 0xDBFF) text.pop_back();
                }
                text += L"…";
            }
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
void ResetThumbnailTracking() {
    app.selectionCountsDirty=true;app.imageLabelsDirty = true; app.dirtyImageLabels.clear();
    app.thumbnailFailed.assign(app.files.size(), false);
    app.thumbnailDone.assign(app.files.size(), false); app.thumbnailRequested.assign(app.files.size(), false);
    app.itemSlots.assign(app.files.size(), -1); app.slotOwners.clear(); app.wantedFirst = 0; app.wantedLast = -1;
    app.thumbnailKeys.assign(app.files.size(),L"");app.wantedItems.clear();
    for(int i=0;i<int(app.files.size());++i)if(IsFolderItem(i))app.thumbnailDone[i]=true;
}
void UpdateMdbDisplayPriority(){
    bool busy=app.folderPending;
    if(app.categoryMode&&ListView_IsGroupViewEnabled(app.list)){for(int i:app.wantedItems)if(i<int(app.thumbnailRequested.size())&&app.thumbnailRequested[i])busy=true;}
    else for(int i=std::max(0,app.wantedFirst);!busy&&i<=app.wantedLast&&i<int(app.thumbnailRequested.size());++i)busy=app.thumbnailRequested[i];
    app.mdb.SetDisplayBusy(busy);
}
void CancelUnwantedThumbnails(){auto& signals=app.thumbnailSignals;signals.erase(std::remove_if(signals.begin(),signals.end(),[](auto& value){auto flag=value.second.lock();if(!flag)return true;if(!WantedThumbnail(value.first))flag->store(true);return false;}),signals.end());perf::Notify();}
void ScheduleThumbnails() {
    if (app.folderPending || app.files.empty() || app.closing) {UpdateMdbDisplayPriority();return;}
    if(app.categoryMode&&ListView_IsGroupViewEnabled(app.list)){
        app.wantedItems=MdbVisibleItems(app.slotLimit,app.thumbnailBudgetLimited);app.wantedFirst=app.wantedItems.empty()?0:app.wantedItems.front();app.wantedLast=app.wantedItems.empty()?-1:app.wantedItems.back();
        CancelUnwantedThumbnails();std::lock_guard<std::mutex> lock(app.mutex);app.jobs.erase(std::remove_if(app.jobs.begin(),app.jobs.end(),[&](const Job& j){if(j.kind!=1||j.diskPrefetch)return false;if(j.index>=0&&j.index<int(app.thumbnailRequested.size()))app.thumbnailRequested[j.index]=false;return true;}),app.jobs.end());
        for(int i:app.wantedItems)if(!app.thumbnailDone[i]&&!app.thumbnailRequested[i]){app.thumbnailRequested[i]=true;app.jobs.push_back(ThumbnailJob(i));}
        UpdateMdbDisplayPriority();app.wake.notify_all();return;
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
    app.thumbnailBudgetLimited = last - first + 1 > app.slotLimit;
    // Visible items precede a small prefetch margin. Both UI slots and queued work are bounded.
    int margin = std::min(32, std::max(0, (app.slotLimit - (last - first + 1)) / 2));
    app.wantedFirst = std::max(0, first - margin); app.wantedLast = std::min({ count - 1, last + margin, app.wantedFirst + app.slotLimit - 1 });
    if(app.selected>=first && app.selected<=last && app.selected>app.wantedLast){app.wantedLast=app.selected;app.wantedFirst=std::max(first,app.wantedLast-app.slotLimit+1);}
    CancelUnwantedThumbnails();std::lock_guard<std::mutex> lock(app.mutex);
    app.jobs.erase(std::remove_if(app.jobs.begin(), app.jobs.end(), [&](const Job& j) {
        if (j.kind != 1 || j.diskPrefetch) return false;
        if (j.index >= 0 && j.index < count) app.thumbnailRequested[j.index] = false;
        return true;
    }), app.jobs.end());
    auto add = [&](int index) {
        if (index < app.wantedFirst || index > app.wantedLast || IsFolderItem(index) || app.thumbnailDone[index] || app.thumbnailRequested[index]) return;
        app.thumbnailRequested[index] = true; app.jobs.push_back(ThumbnailJob(index));
    };
    add(app.selected);
    for (int i = first; i <= std::min(last, app.wantedLast); ++i) add(i);
    for (int i = app.wantedFirst; i < first; ++i) add(i);
    for (int i = last + 1; i <= app.wantedLast; ++i) add(i);
    UpdateMdbDisplayPriority();app.wake.notify_all();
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
HIMAGELIST CreateThumbnails(int width, int& slots, size_t& retained) {
    size_t budget = size_t(app.cacheMB) * 1000000, canvas = size_t(width) * ThumbnailHeight(width) * 4;
    slots = static_cast<int>(std::min(size_t(ThumbnailSlots), budget / 3 / canvas - 5));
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
void ApplyThumbnailSize(bool force) {
    KillTimer(app.window, ZoomTimer);
    if (!force && app.thumbnailWidth == app.activeThumbnailWidth) { SaveSettings(); return; }
    int slots = 0; size_t retained = 0; auto images = CreateThumbnails(app.thumbnailWidth, slots, retained);
    if (!images) {
        app.thumbnailWidth = app.activeThumbnailWidth; Counts(L"サムネイルサイズを変更できませんでした。"); return;
    }
    ++app.thumbnailGeneration; app.currentThumbnailGeneration = app.thumbnailGeneration;
    { std::lock_guard<std::mutex> lock(app.mutex); app.jobs.erase(std::remove_if(app.jobs.begin(), app.jobs.end(), [](auto& j) { return j.kind == 1; }), app.jobs.end()); }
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
    SaveSettings(); Counts(L"サムネイル幅: " + std::to_wstring(app.activeThumbnailWidth) + L"px");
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
    if (message == WM_MOUSEWHEEL && (GET_KEYSTATE_WPARAM(wparam) & MK_CONTROL)) {
        if(app.autoThumbnails){app.autoThumbnails=false;app.thumbnailWidth=std::clamp(((app.activeThumbnailWidth+16)/32)*32,64,256);SaveSettings();}
        int width = WheelThumbnailWidth(app.thumbnailWidth, app.zoomWheel, GET_WHEEL_DELTA_WPARAM(wparam));
        if (width != app.thumbnailWidth) {
            app.thumbnailWidth = width;
            SetTimer(app.window, ZoomTimer, 150, nullptr);
            Counts(L"サムネイル幅: " + std::to_wstring(width) + L"px");
        }
        return 0;
    }
    if (message == WM_MOUSEWHEEL) app.zoomWheel = 0;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, ImagesProc, id);
    BeginMdbInput(window,message,wparam,lparam);
    auto result = DefSubclassProc(window, message, wparam, lparam);
    EndMdbInput(window,message);
    if(message==WM_RBUTTONUP){POINT point{GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};ClientToScreen(window,&point);ShowImageContextMenu(point);}
    if (message == WM_MOUSEWHEEL || message == WM_VSCROLL || message == WM_HSCROLL || message == WM_KEYDOWN || message == WM_SIZE)
        SetTimer(app.window, ThumbnailTimer, 30, nullptr);
    return result;
}
void Results() {
    std::deque<Result> results;
    { std::lock_guard<std::mutex> lock(app.mutex);
      for (int i = 0; i < 2 && !app.results.empty(); ++i) { results.push_back(std::move(app.results.front())); app.results.pop_front(); }
      if (!app.results.empty()) PostMessageW(app.window, WM_RESULTS, 0, 0); }
    app.wake.notify_all();
    for (auto& result : results) {
        auto& job = result.job;
        if(HandleMdbApplyResult(result))continue;
        if(job.kind==-1){AcceptBackdrop(result);continue;}
        if(job.kind==5){
            if(!SidePreviewEnabled()||!CurrentJob(job)||job.index!=app.selected||job.sourceKey!=app.previewSourceKey)continue;
            try{if(job.sourceKey!=ThumbnailCache::Key(job.path))result.error=L"ファイルが変更されました。ロードで再読込みしてください。";}catch(...){result.error=L"ファイルを確認できません。ロードで再読込みしてください。";}
            if(result.error.empty()&&!result.pixels.data.empty()){
                app.previewPixels=std::move(result.pixels);perf::Retain(app.previewPixels);app.previewOriginal=true;app.previewDedicated=true;
                ++app.previewRevision;InvalidateRect(app.preview,nullptr,FALSE);
                Counts(L"元画像の読込み完了");
            }else Counts(L"元画像を読み込めません。プレビュー表示を継続します: "+result.error);
            continue;
        }
        if(job.kind==13){if(!CurrentJob(job)||job.searchGeneration!=app.currentSearchGeneration)continue;if(result.progress){Counts(result.text);continue;}
            app.sorting=false;EnableWindow(app.list,TRUE);StopActivity();SetWindowTextW(app.searchButton,L"検索");UpdateEditorControls();
            if(!result.error.empty()){Counts(L"カテゴリ表示に失敗: "+result.error);continue;}
            if(app.categoryMode==2){app.personRecords=std::move(result.personRecords);if(!app.priorityPerson.empty())BuildPersonView(app.personRecords,app.idNames.Snapshot(),app.priorityPerson,result);}else {app.personRecords.clear();app.priorityPerson.clear();}
            app.categoryCommitting=true;app.mdbRows=std::move(result.mdbRows);CommitDisplay(std::move(result.files),job.preserve);app.categoryCommitting=false;Layout();Counts(L"カテゴリ表示完了");continue;
        }
        if(job.kind==12){
            if(!CurrentJob(job)||job.searchGeneration!=app.currentSearchGeneration)continue;
            app.sorting=false;EnableWindow(app.list,TRUE);StopActivity();UpdateEditorControls();
            if(!result.error.empty()){Counts(L"並べ替え失敗: "+result.error);continue;}
            FlushSelectionUpdate();auto preserve=app.selected>=0?app.files[app.selected]:L"";app.restoreSelection=SelectedFiles();
            app.allFiles=std::move(result.files);std::unordered_set<std::wstring> visible(job.destinations.begin(),job.destinations.end());std::vector<std::wstring> files;for(auto& file:app.allFiles)if(visible.count(file))files.push_back(file);
            ResetCategoryView();app.categoryMode=0;app.sortMode=job.sortMode;CommitDisplay(std::move(files),preserve);SaveSettings();Layout();Counts(L"並べ替え完了");continue;
        }
        if(job.kind==6){if(!CurrentJob(job)||job.searchGeneration!=app.currentSearchGeneration)continue;
            if(result.progress){Counts(result.text);continue;}
            app.searching=false;SetWindowTextW(app.searchButton,L"検索");
            if(!result.error.empty()){Counts(L"検索失敗: "+result.error);continue;}
            if(!GuardTransition([query=job.query,preserve=job.preserve]{StartSearch(query,preserve);}))continue;
            app.appliedQuery=job.query;CommitDisplay(std::move(result.files),job.preserve);Counts((!job.preserve.empty()&&std::none_of(app.files.begin(),app.files.end(),[&](auto& file){return Same(file,job.preserve);})?L"選択画像は検索条件に一致しません。 ":L"")+std::wstring(L"検索完了: ")+std::to_wstring(app.files.size())+L"件"+(result.failures?L"（一部のメタデータを取得できませんでした）":L""));continue;
        }
        if(job.kind==4&&result.progress){if(app.saving)SetActivity(result.text);continue;}
        if(HandleBatchResult(result))continue;
        if(job.kind>=7){if(job.kind==7){app.backupBusy=false;UpdateEditorControls();if(CurrentJob(job)&&result.error.empty())ChooseBackupDeletion(result.backups);else Counts(L"バックアップ一覧取得失敗: "+result.error);}
            else{app.backupBusy=false;UpdateEditorControls();app.cache.Clear();if(!app.folder.empty())OpenFolder(app.folder,true,L"",false);auto message=result.error.empty()?L"バックアップ整理完了。削除できなかった件数: "+std::to_wstring(result.failures):L"バックアップ整理失敗: "+result.error;if(!result.text.empty())message+=L"\r\n"+result.text;Counts(message);if(result.failures||!result.error.empty()||!result.text.empty())MessageBoxW(app.window,message.c_str(),L"バックアップ整理",MB_OK|MB_ICONWARNING);}continue;
        }
        if (job.kind == 4) {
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
        }
        if (job.kind == 3) {
            if (!result.error.empty()) {
                Counts(L"Windowsフォト起動エラー");
                MessageBoxW(app.window, (job.path + L"\r\n\r\n" + result.error).c_str(), L"Windowsフォト起動エラー", MB_OK | MB_ICONWARNING);
            } else Counts(L"Windowsフォトに画像を渡しました。");
            continue;
        }
        if (!CurrentJob(job)) continue;
        if((job.kind==1||job.kind==2)&&!job.sourceKey.empty()){
            bool changed=false;
            try{changed=job.sourceKey!=ThumbnailCache::Key(job.path);}catch(...){changed=true;}
            if(changed){result.error=L"ファイルが外部で変更・削除されました。ロードで再読込みしてください。";
                if(!job.diskPrefetch&&job.index==app.selected){++app.previewRevision;app.previewPixels={};app.previewFailed=true;InvalidateRect(app.preview,nullptr,TRUE);}}
        }
        if (job.kind == 0) {
            app.folderPending = false;
            if (!result.error.empty()) {
                // A failed folder change keeps the old list, including unfinished work.
                app.thumbnailRequested.assign(app.files.size(), false); ScheduleThumbnails();
                if (app.selected >= 0 && !IsFolderItem(app.selected) && app.previewPixels.data.empty())
                    Queue({ 2, app.generation, app.selection, app.selected, app.files[app.selected], L"" }, true);
                SetWindowTextW(app.path,app.folder.c_str());UpdateNavigationControls();Counts(L"フォルダーを開けません: " + result.error); continue;
            }
            if(job.userLoad)app.disk.Visit(job.path);
            app.diskPrefetchCursor=app.diskPrefetchCount=0;
            if(job.clearSearch){app.appliedQuery.clear();SetWindowTextW(app.searchEdit,L"");}
            app.mylistView=false;app.folder=job.path;app.last=job.path;app.allFiles=std::move(result.files);app.directories=std::move(result.directories);app.folderItems={app.directories.begin(),app.directories.end()};CommitNavigation(app.folder,job.navigationIndex);
            app.recent.erase(std::remove_if(app.recent.begin(),app.recent.end(),[&](auto& p){return SameFolderAddress(p,app.folder);}),app.recent.end());
            app.recent.insert(app.recent.begin(),app.folder);if(app.recent.size()>HistoryLimit)app.recent.resize(HistoryLimit);
            RefreshHistory();SetWindowTextW(app.path,app.folder.c_str());SaveSettings();app.mdb.Reconcile(app.folder,app.allFiles);app.mdb.QueueCached(app.allFiles);
            if(app.appliedQuery.empty())CommitDisplay(app.allFiles,job.preserve);else StartSearch(app.appliedQuery,job.preserve);
        } else if (job.kind == 1) {
            if(job.manualCache){FinishManualCache(result);continue;}
            if(job.diskPrefetch){ScheduleBookmarkPrefetch();continue;}
            app.thumbnailRequested[job.index] = false;
            if (!WantedThumbnail(job.index)) continue;
            if (app.thumbnailDone[job.index]) continue;
            app.thumbnailDone[job.index] = true;
            ++app.loaded;
            if (result.error.empty()) {
                int slot = -1;
                if (app.slotOwners.size() < app.slotLimit) slot = static_cast<int>(app.slotOwners.size());
                else for (int i = 0; i < app.slotLimit; ++i) {
                    int owner = app.slotOwners[i];
                    if (!WantedThumbnail(owner)) {
                        slot = i; break;
                    }
                }
                if (slot < 0) { app.thumbnailDone[job.index] = false; continue; }
                auto bitmap = Thumbnail(result.pixels, app.activeThumbnailWidth);
                if (!bitmap) { Counts(L"サムネイル用メモリを確保できません。"); continue; }
                auto mask=EmptyThumbnailMask(bitmap);
                int image = slot + 1;
                if (image >= ImageList_GetImageCount(app.thumbs)) image = ImageList_Add(app.thumbs, bitmap, mask);
                else if (!ImageList_Replace(app.thumbs, image, bitmap, mask)) image = -1;
                if(mask)DeleteObject(mask);
                if (bitmap) DeleteObject(bitmap);
                if (image < 0) { Counts(L"サムネイルを画像一覧に登録できません。"); continue; }
                if (slot == static_cast<int>(app.slotOwners.size())) app.slotOwners.push_back(job.index);
                else {
                    int owner = app.slotOwners[slot];
                    LVITEMW old{}; old.mask = LVIF_IMAGE; old.iItem = owner; old.iImage = 0; ListView_SetItem(app.list, &old);
                    app.itemSlots[owner] = -1; app.thumbnailDone[owner] = false; app.slotOwners[slot] = job.index;
                }
                app.itemSlots[job.index] = slot;
                app.thumbnailKeys[job.index]=job.sourceKey;
                LVITEMW item{}; item.mask = LVIF_IMAGE; item.iItem = job.index; item.iImage = image; ListView_SetItem(app.list, &item);
                if(SidePreviewEnabled()&&job.index==app.selected&&!app.previewDedicated){++app.previewRevision;app.previewPixels=std::move(result.pixels);perf::Retain(app.previewPixels);InvalidateRect(app.preview,nullptr,TRUE);UpdateEditorControls();}
            } else {
                if(SidePreviewEnabled()&&job.index==app.selected&&!app.previewDedicated){app.previewFailed=true;++app.previewRevision;app.previewPixels={};app.metadataReady=false;UpdateEditorControls();InvalidateRect(app.preview,nullptr,TRUE);}
                app.thumbnailFailed[job.index] = true;
                app.dirtyImageLabels.push_back(job.index);
                ArrangeImages();
            }
            bool ready = true;
            if(app.categoryMode&&ListView_IsGroupViewEnabled(app.list)){for(int i:app.wantedItems)ready=ready&&app.thumbnailDone[i];}else for (int i = app.wantedFirst; i <= app.wantedLast; ++i) ready = ready && app.thumbnailDone[i];
            if (ready) Counts(app.thumbnailBudgetLimited ? L"キャッシュ上限により表示範囲の一部を保持しています。" : L"表示範囲のサムネイル読込み完了");
        } else if (job.selection == app.selection && job.index == app.selected) {
            if(SidePreviewEnabled()&&result.error.empty()&&!result.pixels.data.empty()){app.previewPixels=std::move(result.pixels);perf::Retain(app.previewPixels);app.previewDedicated=true;app.previewFailed=false;app.previewSourceKey=job.sourceKey;++app.previewRevision;ScheduleOriginalPreview();}
            app.editable=std::move(result.editable); app.editError=result.editError;
            app.metadataReady=result.error.empty() && result.editError.empty() ; UpdateEditorControls();
            auto text = result.error.empty() ? result.text : job.path + L"\r\n\r\n読込みエラー: " + result.error;
            if (!result.error.empty()) text += L"\r\n" + result.summary.notes + result.summary.xmpDetail;
            ShowSummary(result.summary, result.error.empty() ? L"" : L"画像読込みエラー。解像度を取得できません。\r\n");
            SetWindowTextW(app.details, text.c_str()); InvalidateRect(app.preview, nullptr, TRUE); Counts(result.error.empty() ? L"表示完了" : L"画像読込みエラー");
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
void Layout() {
    UiRepaintBatch paintBatch(app.window);

    RECT r{}; GetClientRect(app.window, &r); int width = r.right, height = r.bottom;
    // Move the toolbar as one batch and discard copied pixels from old positions.
    // Sequential MoveWindow(..., TRUE) can repaint while siblings still overlap.
    struct ToolbarPosition { HWND window; int x, y, width, height; };
    const int gap=8,margin=8,buttonH=UiControlHeight(),row=buttonH+gap;
    bool icons=app.fontPt>=18;
    auto buttonWidth=[&](int id,int minimum){return icons&&(id==Browse||id==Bookmarks||id==Options||id==Help||id==SortMenu)?buttonH:std::max(minimum,UiTextWidth(Text(AppControl(id)))+20);};
    std::vector<ToolbarPosition> toolbar;
    auto put=[&](HWND h,int x,int y,int w,int height){toolbar.push_back({h,x,y,std::max(1,w),height});};
    int arrow=std::max(28,buttonH),folderW=buttonWidth(Browse,80),reloadW=arrow;
    int x=margin,y=margin;
    put(AppControl(HistoryBack),x,y,arrow,buttonH);x+=arrow+gap;
    put(AppControl(HistoryForward),x,y,arrow,buttonH);x+=arrow+gap;
    int pathW=std::max(40,width-margin-x-folderW-reloadW-2*gap);
    put(app.path,x,y,pathW,buttonH);x+=pathW+gap;
    put(AppControl(OpenPath),x,y,reloadW,buttonH);x+=reloadW+gap;
    put(AppControl(Browse),x,y,folderW,buttonH);
    ShowWindow(app.history,SW_HIDE);ShowWindow(AppControl(ResetView),SW_HIDE);
    ShowWindow(app.placement,SW_HIDE);
    y+=row;
    int searchW=std::max(64,UiTextWidth(Text(app.searchButton))+20);
    int modeW=std::max(110,UiTextWidth(L"メタデータ検索")+20);
    int recordW=std::max(112,UiTextWidth(L"停止処理中…")+20);
    int indicatorW=std::max(72,UiTextWidth(L"記録停止中")+12);
    int searchWidth=width-2*margin-searchW-modeW-recordW-indicatorW-4*gap;
    bool stacked=searchWidth<UiScale(120);
    if(stacked)searchWidth=width-2*margin-searchW-modeW-2*gap;
    x=margin;put(app.searchEdit,x,y,searchWidth,buttonH);x+=searchWidth+gap;
    SetWindowTextW(AppControl(SearchMode),app.metadataSearch?L"メタデータ検索":L"ファイル名検索");
    put(AppControl(SearchMode),x,y,modeW,buttonH);x+=modeW+gap;
    put(app.searchButton,x,y,searchW,buttonH);x+=searchW+gap;
    if(stacked){y+=row;x=margin;}
    put(AppControl(RecordToggle),x,y,recordW,buttonH);x+=recordW+gap;
    put(AppControl(RecordIndicator),x,y,indicatorW,buttonH);
    y+=row;x=margin;
    const wchar_t* categories[]{L"分類：なし",L"タグ別",L"人物別",L"",L"ワールド別",L"グループ別",L"撮影者別"};
    SetWindowTextW(AppControl(CategoryMenu),categories[std::clamp(app.displayCategoryMode,0,6)]);
    const wchar_t* orders[]{L"名前 昇順 ▼",L"名前 降順 ▼",L"作成日 昇順 ▼",L"作成日 降順 ▼"};
    SetWindowTextW(AppControl(SortMenu),app.displayCategoryMode?L"通常の順序 ▼":orders[std::clamp(app.sortMode,0,3)]);
    bool compact=width<UiScale(1000);
    ShowWindow(AppControl(ViewMenu),compact?SW_HIDE:SW_SHOW);
    ShowWindow(AppControl(Options),compact?SW_HIDE:SW_SHOW);
    for(int id:{Bookmarks,CategoryMenu,ViewMenu,Options,SortMenu,MyListsMenu,Help}){
        if(compact&&(id==ViewMenu||id==Options))continue;
        auto h=AppControl(id);
        SendMessageW(h,BM_SETSTYLE,BS_PUSHBUTTON,FALSE);
        int w=std::max(80,UiTextWidth(Text(h))+24);
        if(x+w>width-margin&&x>margin){x=margin;y+=row;}
        put(h,x,y,w,buttonH);x+=w+gap;
    }
    SendMessageW(AppControl(Browse),BM_SETSTYLE,icons?BS_OWNERDRAW:BS_PUSHBUTTON,FALSE);
    int listTop=y+row, statusH=std::max(24,UiLineHeight()+4);
    auto positions = BeginDeferWindowPos(int(toolbar.size()));
    for (const auto& control : toolbar) {
        if (!positions) break;
        positions = DeferWindowPos(positions, control.window, nullptr, control.x, control.y, control.width, control.height,
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    }
    if (!positions || !EndDeferWindowPos(positions)) {
        for (const auto& control : toolbar) SetWindowPos(control.window, nullptr, control.x, control.y, control.width, control.height,
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    }
    RECT list{ 8, listTop, width - 8, height - statusH - 12 }, side = list;
    bool noSide=app.layout==L"none";
    ShowWindow(app.side,noSide?SW_HIDE:SW_SHOW);
    if (noSide) {}
    else if (app.layout == L"bottom") { int split = std::max(listTop+(app.categoryMode==2?164:app.categoryMode?112:80),height-statusH-12-std::clamp(app.sideHeight,120,std::max(120,height-listTop-116))); list.bottom = split - 4; side.top = split + 4; }
    else {
        int sideWidth = std::clamp(app.sideWidth,280,std::max(280,width-176));
        if (app.layout == L"left") { side.right = 8 + sideWidth; list.left = side.right + 8; }
        else { side.left = width - 8 - sideWidth; list.right = side.left - 8; }
    }
    app.splitter=noSide?RECT{}:app.layout==L"bottom"?RECT{8,list.bottom,width-8,side.top}:app.layout==L"left"?RECT{side.right,listTop,list.left,height-statusH-12}:RECT{list.right,listTop,side.left,height-statusH-12};
    LayoutCategoryBar(list);
    MoveWindow(app.list, list.left, list.top, std::max(1L, list.right - list.left), std::max(1L, list.bottom - list.top), TRUE);
    MoveWindow(app.side,side.left,side.top,std::max(1L,side.right-side.left),std::max(1L,side.bottom-side.top),FALSE);
    ShowWindow(app.side,noSide?SW_HIDE:SW_SHOW);LayoutSideView();
    MoveWindow(app.status, 8, height - statusH - 4, width - 16, statusH, TRUE);
    if(app.autoThumbnails){int available=std::max(64L,list.right-list.left-GetSystemMetrics(SM_CXVSCROLL)-4);int gap=app.hideFileNames?2:8;int span=256+gap;int columns=std::max(1,(available+span-1)/span);int desired=std::clamp(available/columns-gap,64,256);if(desired!=app.thumbnailWidth){app.thumbnailWidth=desired;SetTimer(app.window,ZoomTimer,150,nullptr);}}
    ArrangeImages();
    SyncBackdrop();mylist::LayoutEmbedded();
    // UiRepaintBatch submits one final repaint after every child is in place.
}
void LayoutSimple() {
    if (!app.simple) return;
    if(app.side&&!app.sideLayout){LayoutSideView();return;}
    if(app.side&&!app.sideMeasuring&&!app.simpleLayoutDirty){PlacePageButtons();return;}
    RECT area{}; GetClientRect(app.simple, &area);
    int labelWidth = 72;
    HDC measure=GetDC(app.simple);auto measuredFont=SelectObject(measure,UiFont());for(auto label:app.simpleLabels){auto text=Text(label);SIZE extent{};GetTextExtentPoint32W(measure,text.c_str(),int(text.size()),&extent);labelWidth=std::max(labelWidth,int(extent.cx)+4);}SelectObject(measure,measuredFont);ReleaseDC(app.simple,measure);
    labelWidth=std::min(labelWidth,std::min(UiScale(160),std::max(48,int(area.right)/2)));
    HDC dc = GetDC(app.simple); auto previous = SelectObject(dc, UiFont()); TEXTMETRICW metrics{}; GetTextMetricsW(dc, &metrics); SelectObject(dc, previous); ReleaseDC(app.simple, dc);
    int y = 2;
    for (size_t i = 0; i < app.simpleValues.size(); ++i) {
        auto value=Text(app.simpleValues[i]);bool visible=value.find_first_not_of(L" \t\r\n")!=std::wstring::npos;
        ShowWindow(app.simpleLabels[i],visible?SW_SHOWNA:SW_HIDE);ShowWindow(app.simpleValues[i],visible?SW_SHOWNA:SW_HIDE);
        if(!visible)continue;
        bool buttons=std::any_of(activeLinks.begin(),activeLinks.end(),[&](auto& link){return link.field==i;});int gutter=buttons?UiScale(28):0;
        bool stacked=app.fontPt>=18&&area.right<labelWidth+gutter+140;int valueY=y+(stacked?UiLineHeight()+6:0),valueX=stacked?12+gutter:labelWidth+12+gutter,valueW=std::max(1,int(area.right)-valueX-12);
        MoveWindow(app.simpleValues[i],valueX,valueY-app.simpleScroll,valueW,UiLineHeight()+4,FALSE);
        int lines=static_cast<int>(SendMessageW(app.simpleValues[i],EM_GETLINECOUNT,0,0));
        int height=std::max(UiLineHeight()+4,lines*(buttons?std::max(22,UiScale(20)+2):static_cast<int>(metrics.tmHeight+metrics.tmExternalLeading))+4);
        MoveWindow(app.simpleLabels[i],8,y+(buttons&&!stacked?6:2)-app.simpleScroll,stacked?int(area.right)-16:labelWidth,UiLineHeight()+4,FALSE);
        MoveWindow(app.simpleValues[i],valueX,valueY-app.simpleScroll,valueW,height,FALSE);
        y=valueY;
        y += height + 2;
    }

    auto note = Text(app.simpleNote);ShowWindow(app.simpleNote,note.empty()?SW_HIDE:SW_SHOWNA);
    MoveWindow(app.simpleNote, 8, y - app.simpleScroll, std::max(40L, area.right - 16), 24, FALSE);
    int lines = static_cast<int>(SendMessageW(app.simpleNote, EM_GETLINECOUNT, 0, 0));
    int noteHeight = note.empty() ? 0 : std::max(UiLineHeight()+4, lines * static_cast<int>(metrics.tmHeight + metrics.tmExternalLeading) + 4);
    MoveWindow(app.simpleNote, 8, y - app.simpleScroll, std::max(40L, area.right - 16), std::max(1, noteHeight), FALSE);
    app.simpleContentHeight = y + noteHeight + 2;
    int position = app.side ? 0 : std::clamp(app.simpleScroll, 0, std::max(0, app.simpleContentHeight - static_cast<int>(area.bottom)));
    SCROLLINFO scroll{ sizeof(scroll), SIF_RANGE | SIF_PAGE | SIF_POS }; scroll.nMax = app.simpleContentHeight - 1; scroll.nPage = area.bottom; scroll.nPos = position; if(!app.side)SetScrollInfo(app.simple, SB_VERT, &scroll, TRUE);else ShowScrollBar(app.simple,SB_VERT,FALSE);
    if (position != app.simpleScroll) { app.simpleScroll = position; LayoutSimple(); return; }
    app.simpleLayoutDirty=false;if(!app.sideMeasuring)PlacePageButtons();
    // Repaint unchanged labels as well as values, after all positions are final.
    // The pane clips children, so invalidating only its background is insufficient.
    if(!UiRepaintActive())RedrawWindow(app.simple, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
LRESULT CALLBACK SimpleProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if(message==WM_COMMAND&&HIWORD(wparam)==BN_CLICKED){OpenPageButton(reinterpret_cast<HWND>(lparam));return 0;}
    if (message == WM_VSCROLL || message == WM_MOUSEWHEEL) {
        if(app.side)return SendMessageW(app.side,message,wparam,lparam);
        RECT area{}; GetClientRect(window, &area); int position = app.simpleScroll;
        if (message == WM_MOUSEWHEEL) {
            app.simpleWheel += GET_WHEEL_DELTA_WPARAM(wparam);
            while (abs(app.simpleWheel) >= WHEEL_DELTA) { int direction = app.simpleWheel > 0 ? -1 : 1; position += direction * 60; app.simpleWheel += direction * WHEEL_DELTA; }
        } else {
            switch (LOWORD(wparam)) {
            case SB_LINEUP: position -= 24; break; case SB_LINEDOWN: position += 24; break;
            case SB_PAGEUP: position -= area.bottom; break; case SB_PAGEDOWN: position += area.bottom; break;
            case SB_TOP: position = 0; break; case SB_BOTTOM: position = app.simpleContentHeight; break;
            case SB_THUMBTRACK: case SB_THUMBPOSITION: { SCROLLINFO scroll{ sizeof(scroll), SIF_TRACKPOS }; GetScrollInfo(window, SB_VERT, &scroll); position = scroll.nTrackPos; break; }
            }
        }
        app.simpleScroll = std::clamp(position, 0, std::max(0, app.simpleContentHeight - static_cast<int>(area.bottom))); LayoutSimple(); return 0;
    }
    if (message == WM_SIZE) { LayoutSimple(); return 0; }
    return DefWindowProcW(window, message, wparam, lparam);
}
LRESULT CALLBACK SummaryValueProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR) {
    if (message == WM_MOUSEWHEEL) return SendMessageW(app.simple, message, wparam, lparam);
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, SummaryValueProc, id);
    return DefSubclassProc(window, message, wparam, lparam);
}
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
        app.bookmarks.push_back(path); ConfigureDiskCache(); SaveSettings(); Counts(L"ブックマークに追加しました。"); return true;
    } catch (...) { Counts(L"ブックマークに追加できません。フォルダーを確認してください。"); return false; }
}
void RemoveBookmark(size_t index) {
    if (index >= app.bookmarks.size()) return;
    app.bookmarks.erase(app.bookmarks.begin() + index); ConfigureDiskCache(); SaveSettings(); Counts(L"ブックマークを削除しました。");
}
INT_PTR CALLBACK CacheDialog(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_INITDIALOG) {ApplyUiFont(dialog);
        SetWindowLongPtrW(dialog, DWLP_USER, lparam); SetWindowTextW(dialog, L"画像サムネイルキャッシュ上限");
        auto child = [&](const wchar_t* type, const wchar_t* text, DWORD style, int x, int y, int width, int height, int id) {
            auto control = CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style, x, y, width, height, dialog, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE); return control;
        };
        child(L"STATIC", L"上限（MB、16〜2048の整数）", 0, 12, 12, 350, 24, 0);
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
            MessageBoxW(dialog, L"16〜2048MBの整数を入力してください。", L"入力エラー", MB_OK | MB_ICONWARNING); return TRUE;
        }
        *reinterpret_cast<int*>(GetWindowLongPtrW(dialog, DWLP_USER)) = value; EndDialog(dialog, IDOK); return TRUE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wparam) == IDCANCEL)) { EndDialog(dialog, IDCANCEL); return TRUE; }
    return FALSE;
}
void ChangeCacheLimit(int mb) {
    if (mb < 16 || mb > 2048 || mb == app.cacheMB) return;
    int previous = app.cacheMB; auto generation = app.thumbnailGeneration;
    app.cacheMB = mb; ApplyThumbnailSize(true);
    if (generation == app.thumbnailGeneration) app.cacheMB = previous;
    else Counts(L"画像サムネイルキャッシュ上限: " + std::to_wstring(mb) + L" MB");
}
void ToggleHistorySaving() {
    app.saveHistory = !app.saveHistory;
    if (!app.saveHistory) { app.recent.clear(); if (!app.folder.empty()) app.recent.push_back(app.folder); RefreshHistory(); }
    SaveSettings(); Counts(app.saveHistory ? L"フォルダ履歴保存: ON" : L"フォルダ履歴保存: OFF（起動中のみ保持）");
}
INT_PTR ShowCacheLimitDialog(int& mb) {
    struct { DLGTEMPLATE dialog; WORD menu, windowClass, title; } resource{};
    resource.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER;
    resource.dialog.cx = 240; resource.dialog.cy = 96;
    return DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &resource.dialog, app.window, CacheDialog, reinterpret_cast<LPARAM>(&mb));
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
    AppendMenuW(storage,MF_STRING|(app.saveHistory?MF_CHECKED:0),2,L"フォルダー履歴保存");
    AppendMenuW(storage,MF_STRING|(app.autoBackup?MF_CHECKED:0),3,L"自動バックアップ");
    auto backup=L"バックアップ作成数上限："+std::to_wstring(app.backupLimit)+L"…";
    AppendMenuW(storage,MF_STRING,4,backup.c_str());
    AppendMenuW(storage,MF_STRING,5,L"バックアップ削除…");
    AppendMenuW(storage,MF_STRING,21,L"旧バックアップを移行…");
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
    if(action==24){perf::ShowDialog(app.window);}
    else if(action==23){try{mylist::Show(app.window,SelectedFiles());}catch(const std::exception& e){MessageBoxW(app.window,winrt::to_hstring(e.what()).c_str(),L"マイリスト",MB_OK|MB_ICONERROR);}}
    else if(action==22){ShowExportSettings();}
    else if(action==21){try{if(app.saving||app.backupBusy)return;auto ledger=AppDataFile(AppDirectory(),L"backups.json");auto records=ReadBackupLedger(ledger);size_t count=0;for(auto& e:records)if(fs::path(e.path).parent_path()!=BackupStorageFolder(ledger))++count;auto message=std::to_wstring(count)+L"件の旧管理バックアップをautobackupへ移行します。元画像との対応は保持し、容量超過時は古いABから整理します。移行元は検証後にごみ箱へ移動します。続けますか？";if(!count){MessageBoxW(app.window,L"移行対象はありません。",L"バックアップ移行",MB_OK);return;}if(MessageBoxW(app.window,message.c_str(),L"バックアップ移行",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)return;Job job{15,app.generation};job.destination=ledger.wstring();app.backupBusy=true;UpdateEditorControls();Queue(std::move(job));}catch(const std::exception& e){MessageBoxW(app.window,winrt::to_hstring(e.what()).c_str(),L"バックアップ移行",MB_OK|MB_ICONERROR);}catch(...){MessageBoxW(app.window,L"バックアップ管理記録を確認してください。",L"バックアップ移行",MB_OK|MB_ICONERROR);}}
    else if(action==19){ChooseBackdrop();}
    else if(action==20){ClearBackdrop();}
    else if(action==18){ShowFontDialog();}
    else if(action==17){ShowMdbDialog();}
    else if(action==16){ToggleFileNames();}
    else if(action==15){app.idLinks=!app.idLinks;FormatLinks();LayoutSimple();SaveSettings();}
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
void BookmarkMenu() {
    auto menu = BuildBookmarkMenu();
    RECT rect{}; GetWindowRect(AppControl( Bookmarks), &rect);
    auto action = TrackUiMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN, rect.left, rect.bottom, app.window, nullptr); DestroyMenu(menu);
    if (action == 1) AddBookmark(Text(app.path));
    else if(action==2)SetBookmarkCache(!app.bookmarkCache);
    else if(action==3)StartManualCache();
    else if (action >= 1000 && action < 1000 + app.bookmarks.size()) LoadAddress(app.bookmarks[action - 1000]);
    else if (action >= 3000 && action < 3000 + app.bookmarks.size()) RemoveBookmark(action - 3000);
}
HWND Control(LPCWSTR type, LPCWSTR text, DWORD style, int id) {
    HWND control = CreateWindowExW(_wcsicmp(type,MSFTEDIT_CLASS)==0?WS_EX_TRANSPARENT:0, type, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1, app.sideBuilding?app.side:app.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE); return control;
}
LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if(app.closing&&(message==WM_COMMAND||message==WM_TIMER))return 0;
    if(TrayMessage(window,message,wparam,lparam))return 0;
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
        app.simple = Control(L"KuniSimple", L"", WS_VSCROLL | WS_CLIPCHILDREN, 0);
        SetWindowLongPtrW(app.simple, GWL_EXSTYLE, GetWindowLongPtrW(app.simple, GWL_EXSTYLE) | WS_EX_CONTROLPARENT);
        const wchar_t* labels[]{ L"ファイル名", L"容量", L"解像度", L"作成日時", L"撮影者", L"ワールド名", L"ワールドID", L"モデル", L"タグ", L"同室者", L"モデル候補" };
        for (size_t i = 0; i < app.simpleValues.size(); ++i) {
            app.simpleLabels[i] = Control(L"STATIC", labels[i], SS_LEFT, 0); SetParent(app.simpleLabels[i], app.simple);
            app.simpleValues[i] = Control((i==6||i==8||i==9)?MSFTEDIT_CLASS:L"EDIT", L"", ES_MULTILINE | ES_READONLY | WS_TABSTOP, 0); SetParent(app.simpleValues[i], app.simple);
            if(i==6||i==8||i==9){SendMessageW(app.simpleValues[i],EM_SETEVENTMASK,0,0);SendMessageW(app.simpleValues[i],EM_AUTOURLDETECT,FALSE,0);}
            SendMessageW(app.simpleValues[i], EM_SETLIMITTEXT, 0x7ffffffe, 0); SetWindowSubclass(app.simpleValues[i], SummaryValueProc, 1, 0);
        }

        app.simpleNote = Control(L"EDIT", L"画像を選択してください。", ES_MULTILINE | ES_READONLY | WS_TABSTOP, 0); SetParent(app.simpleNote, app.simple);
        SendMessageW(app.simpleNote, EM_SETLIMITTEXT, 0x7ffffffe, 0); SetWindowSubclass(app.simpleNote, SummaryValueProc, 1, 0);
        app.details = Control(L"EDIT", L"画像を選択してください。", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_BORDER | WS_TABSTOP, Details);
        SendMessageW(app.details, EM_SETLIMITTEXT, 0x7ffffffe, 0);
        app.editButton=Control(L"BUTTON",L"編集",WS_TABSTOP,EditMetadata);
        app.saveButton=Control(L"BUTTON",L"保存",WS_TABSTOP,SaveMetadata);
        app.cancelButton=Control(L"BUTTON",L"キャンセル",WS_TABSTOP,CancelMetadata);
        app.editStatus=Control(L"STATIC",L"PNG/JPEG/WebPの上書き・別名コピー保存に対応。",SS_LEFT,0);
        app.editorUi.Create(app.side);CreateOcrUi();app.sideBuilding=false;UpdateEditorControls();
        app.status = Control(L"STATIC", L"フォルダーを選択してください。", SS_LEFT, 0);
        InstallBackdropControls();SetAppFont(app.fontName,app.fontPt,false);RefreshHistory(); ApplyTheme(); Layout(); perf::Configure(app.performanceMode);perf::SetUiPump([]{MSG m{};while(PeekMessageW(&m,app.window,WM_RESULTS,WM_RESULTS,PM_REMOVE))DispatchMessageW(&m);});app.activeWorkers=2;app.searchWorker=std::thread(SearchWorker);app.worker=std::thread(Worker,false,0u);perf::EnsureWorkers();
        if(!app.backgroundPath.empty())RequestBackdrop(app.backgroundPath);
        if (!app.settingsError.empty()) MessageBoxW(window, app.settingsError.c_str(), L"設定読込みエラー", MB_OK | MB_ICONWARNING);
        if (!app.last.empty()) { SetWindowTextW(app.path, app.last.c_str()); OpenFolder(app.last,false,L"",false); }
        return 0;
    }
    case WM_PRINTCLIENT: {RECT r{};GetClientRect(window,&r);PaintBackdrop(window,reinterpret_cast<HDC>(wparam),r);return 0;}
    case WM_ERASEBKGND: {RECT r{};GetClientRect(window,&r);PaintBackdrop(window,reinterpret_cast<HDC>(wparam),r);if(app.layout!=L"none"){auto brush=CreateSolidBrush(app.darkTheme?RGB(70,70,70):RGB(210,210,210));FillRect(reinterpret_cast<HDC>(wparam),&app.splitter,brush);DeleteObject(brush);}return 1;}
    case WM_SETTINGCHANGE: case WM_THEMECHANGED: app.imageLabelsDirty = true; ApplyTheme();return 0;
    case WM_SYSCOLORCHANGE: app.imageLabelsDirty = true; ApplyTheme();EnumChildWindows(window,[](HWND child,LPARAM){SendMessageW(child,WM_SYSCOLORCHANGE,0,0);return TRUE;},0);return 0;
    case WM_MEASUREITEM: {auto measure=reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);if(measure->CtlType==ODT_COMBOBOX){measure->itemHeight=UiControlHeight()-6;return TRUE;}break;}
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN: return ThemeControlColor(reinterpret_cast<HDC>(wparam),reinterpret_cast<HWND>(lparam));
    case WM_APPCOMMAND: {int command=GET_APPCOMMAND_LPARAM(lparam);if(command==APPCOMMAND_BROWSER_BACKWARD||command==APPCOMMAND_BROWSER_FORWARD){NavigateHistory(command==APPCOMMAND_BROWSER_BACKWARD?-1:1);return TRUE;}break;}
    case WM_DRAWITEM: if(DrawBrowserButton(reinterpret_cast<DRAWITEMSTRUCT*>(lparam)))return TRUE;if(DrawOcrButton(reinterpret_cast<DRAWITEMSTRUCT*>(lparam)))return TRUE;if(DrawRecording(reinterpret_cast<DRAWITEMSTRUCT*>(lparam)))return TRUE;if(ThemeDrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(lparam)))return TRUE;break;
    case WM_SETCURSOR: {POINT p{};GetCursorPos(&p);ScreenToClient(window,&p);if(PtInRect(&app.splitter,p)){SetCursor(LoadCursorW(nullptr,app.layout==L"bottom"?IDC_SIZENS:IDC_SIZEWE));return TRUE;}break;}
    case WM_LBUTTONDOWN: {POINT p{GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};if(PtInRect(&app.splitter,p)){app.draggingSplitter=true;SetCapture(window);return 0;}break;}
    case WM_MOUSEMOVE: if(app.draggingSplitter){RECT r{};GetClientRect(window,&r);if(app.layout==L"bottom")app.sideHeight=std::clamp(int(r.bottom-std::max(24,UiLineHeight()+4)-12-GET_Y_LPARAM(lparam)),120,10000);else app.sideWidth=std::clamp(app.layout==L"left"?GET_X_LPARAM(lparam)-8:int(r.right-8-GET_X_LPARAM(lparam)),280,std::max(280,int(r.right)-176));Layout();return 0;}break;
    case WM_LBUTTONUP: if(app.draggingSplitter){app.draggingSplitter=false;ReleaseCapture();SaveSettings();return 0;}break;
    case WM_CAPTURECHANGED: if(app.draggingSplitter){app.draggingSplitter=false;SaveSettings();}break;
    case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lparam)->ptMinTrackSize={760,std::max(520,4*(UiControlHeight()+8)+180)};return 0;
    case WM_SIZE: if (wparam != SIZE_MINIMIZED) Layout(); return 0;
    case WM_TIMER:
        if(wparam==RecordTimer){PollImageExport();ObservationTick();RefreshMdbApplyUi();MdbTick();ScheduleBookmarkPrefetch();PollUpdateChecker();stage3::AutoTick();UpdateRecordingControls(true);RefreshOcrUi();RefreshPreview();if(!app.previewOriginalRequested)ScheduleOriginalPreview();return 0;}
        if(wparam==ActivityTimer){++app.activityFrame;Status(L"");return 0;}
        if (wparam == ZoomTimer) { ApplyThumbnailSize(); return 0; }
        if (wparam == ThumbnailTimer) { KillTimer(window, ThumbnailTimer); ScheduleThumbnails(); return 0; } break;
    case WM_APP+4: RefreshPreview();return 0;
    case WM_COMMAND:
        if(OcrCommand(LOWORD(wparam),HIWORD(wparam)))return 0;
        if(app.closing)return 0;
        FlushSelectionUpdate();
        switch (LOWORD(wparam)) {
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
        case SortMenu: {auto menu=CreatePopupMenu();const wchar_t* labels[]{L"ファイル名 昇順",L"ファイル名 降順",L"作成日 昇順",L"作成日 降順"};for(int i=0;i<4;++i)AppendMenuW(menu,MF_STRING|(!app.categoryMode&&i==app.sortMode?MF_CHECKED:0),i+1,labels[i]);if(app.categoryMode)AppendMenuW(menu,MF_STRING|MF_GRAYED,0,L"選択すると通常一覧へ切替");RECT r{};GetWindowRect(AppControl(SortMenu),&r);auto action=TrackUiMenu(menu,TPM_RETURNCMD,r.left,r.bottom,window,nullptr);DestroyMenu(menu);if(action>=1&&action<=4)RequestSort(action-1);Layout();break;}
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
                    if (app.thumbnailFailed[tip->iItem]) name += L" [読込みエラー]";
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
    case WM_APP+40: perf::Probe();return 0;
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
        KillTimer(window, ThumbnailTimer);StopActivity();CancelMdbApply();app.closing=true;StopUpdateChecker();StopOcrUi();StopObservation();stage3::Shutdown();TrayShutdown();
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

void UpdateEditorControls(const MetadataEdit* snapshot,const std::wstring* validation) {
    RefreshMdbApplyUi();
    EnableWindow(AppControl(3050),!app.saving&&!app.backupBusy&&!app.sorting&&!app.searching&&!app.folderPending);
    MetadataEdit local;if(!snapshot&&app.editing)local=app.editorUi.Read();const auto& edit=snapshot?*snapshot:local;
    auto error=validation?*validation:edit.Validate();
    EnableWindow(app.editButton,(SelectedImageCount()>1||(app.metadataReady&&!IsFolderItem(app.selected))) && !app.editing && !app.saving && !app.backupBusy && !app.batchLoading && !app.sorting && !app.folderPending && app.selected>=0);
    EnableWindow(app.saveButton,app.editing && !ImageExportBusy() && !app.saving && !app.backupBusy && !app.sorting && edit.Changed() && error.empty());
    EnableWindow(app.cancelButton,app.editing && (!app.saving||!app.batchFiles.empty()) && !app.backupBusy && !app.sorting);SetWindowTextW(app.cancelButton,app.saving&&!app.batchFiles.empty()?L"一括保存中止":L"キャンセル");
    for(int id:{OpenPath,Browse,ResetView,History,Bookmarks,SearchButton,SearchMode,ViewMenu,CategoryMenu,Options,SortMenu,MyListsMenu})EnableWindow(AppControl(id),!app.saving&&!app.backupBusy&&!app.sorting);
    if(ImageExportBusy())EnableWindow(AppControl(Options),FALSE);
    UpdateNavigationControls();
    SetWindowPos(app.cancelButton,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    RedrawWindow(app.cancelButton,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW);
    if(app.editing && !app.saving){if(!error.empty())SetWindowTextW(app.editStatus,error.c_str());}
    else if(!app.editError.empty() && !app.editing)SetWindowTextW(app.editStatus,(L"編集不可: "+app.editError).c_str());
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
