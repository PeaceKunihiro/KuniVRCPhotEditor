#include "ViewerRuntime.h"
#include "ImageDecode.h"
#include "ImageExport.h"
#include "Performance.h"
#include "V048Features.h"
#include <windowsx.h>
#include <richedit.h>
#include <regex>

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

void LayoutSimple() {
    if (!app.simple) return;
    if(app.side&&!app.sideLayout){LayoutSideView();return;}
    if(app.side&&!app.sideMeasuring&&!app.simpleLayoutDirty){PlacePageButtons();return;}
    RECT area{}; GetClientRect(app.simple, &area);
    int labelWidth = 72;
    HDC measure=GetDC(app.simple);auto measuredFont=SelectObject(measure,UiFont());for(auto label:app.simpleLabels){auto text=Text(label);SIZE extent{};GetTextExtentPoint32W(measure,text.c_str(),int(text.size()),&extent);labelWidth=std::max(labelWidth,int(extent.cx)+4);}SelectObject(measure,measuredFont);ReleaseDC(app.simple,measure);
    labelWidth=std::min(labelWidth,std::min(UiScale(160),std::max(48,int(area.right)/2)));
    HDC dc = GetDC(app.simple); auto previous = SelectObject(dc, UiFont()); TEXTMETRICW metrics{}; GetTextMetricsW(dc, &metrics); SelectObject(dc, previous); ReleaseDC(app.simple, dc);
    const bool stacked=area.right<labelWidth+UiScale(28+140+24);
    int y = 2;
    for (size_t i = 0; i < app.simpleValues.size(); ++i) {
        auto value=Text(app.simpleValues[i]);bool visible=value.find_first_not_of(L" \t\r\n")!=std::wstring::npos;
        ShowWindow(app.simpleLabels[i],visible?SW_SHOWNA:SW_HIDE);ShowWindow(app.simpleValues[i],visible?SW_SHOWNA:SW_HIDE);
        if(!visible)continue;
        bool buttons=std::any_of(activeLinks.begin(),activeLinks.end(),[&](auto& link){return link.field==i;});int gutter=buttons?UiScale(28):0;
        int valueY=y+(stacked?UiLineHeight()+6:0),valueX=stacked?12+gutter:labelWidth+12+gutter,valueW=std::max(1,int(area.right)-valueX-12);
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
    if(message==WM_ERASEBKGND){RECT r{};GetClientRect(window,&r);PaintBackdrop(window,reinterpret_cast<HDC>(wparam),r);return 1;}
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
    if (message == WM_SIZE) { if(!app.sideLayout)LayoutSimple(); return 0; }
    return DefWindowProcW(window, message, wparam, lparam);
}
namespace {
LRESULT CALLBACK SummaryValueProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR) {
    if (message == WM_MOUSEWHEEL) return SendMessageW(app.simple, message, wparam, lparam);
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, SummaryValueProc, id);
    return DefSubclassProc(window, message, wparam, lparam);
}

}

void CreateImageInformationControls() {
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
}

void ApplyImageInformationResult(Result& result) {
    const auto& job = result.job;
    const bool loaded = result.error.empty();
    if (SidePreviewEnabled() && loaded && !result.pixels.data.empty()) {
        app.previewPixels = std::move(result.pixels);
        perf::Retain(app.previewPixels);
        app.previewDedicated = true;
        app.previewFailed = false;
        app.previewSourceKey = job.sourceKey;
        ++app.previewRevision;
        ScheduleOriginalPreview();
    }
    app.editable = std::move(result.editable);
    app.editError = result.editError;
    app.metadataReady = loaded && result.editError.empty();
    UpdateEditorControls();
    auto text = loaded ? result.text : job.path + L"\r\n\r\n読込みエラー: " + result.error;
    if (!loaded) text += L"\r\n" + result.summary.notes + result.summary.xmpDetail;
    ShowSummary(result.summary, loaded ? L"" : L"画像読込みエラー。解像度を取得できません。\r\n");
    SetWindowTextW(app.details, text.c_str());
    InvalidateRect(app.preview, nullptr, TRUE);
    Counts(loaded ? L"プレビュー表示完了" : L"画像読込みエラー");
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
    EnableWindow(app.searchButton,!app.saving&&!app.backupBusy);EnableWindow(AppControl(SortMenu),!app.saving&&!app.backupBusy);EnableWindow(AppControl(CategoryMenu),!app.saving&&!app.backupBusy);
    if(ImageExportBusy())EnableWindow(AppControl(Options),FALSE);
    UpdateNavigationControls();
    SetWindowPos(app.cancelButton,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    RedrawWindow(app.cancelButton,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW);
    if(app.editing && !app.saving){if(!error.empty())SetWindowTextW(app.editStatus,error.c_str());}
    else if(!app.editError.empty() && !app.editing)SetWindowTextW(app.editStatus,(L"編集不可: "+app.editError).c_str());
}

Pixels Decode(IWICImagingFactory* factory, IWICBitmapFrameDecode* frame, UINT maxWidth, UINT maxHeight) {
    image::Request request;request.width=maxWidth;request.height=maxHeight;return image::FromWicFrame(factory,frame,request);
}
void ReadWicMetadata(IWICMetadataQueryReader* reader, const std::wstring& prefix, std::wstring& output, int depth, int& count, bool& unsupported, bool& failed) {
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
            if (SUCCEEDED(value.punkVal->QueryInterface(IID_PPV_ARGS(&child)))) ReadWicMetadata(child.Get(), prefix + tag, output, depth + 1, count, unsupported, failed);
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
    if (SUCCEEDED(hr)) ReadWicMetadata(reader.Get(), L"", output, 0, count, unsupported, failed);
    else if (hr != WINCODEC_ERR_UNSUPPORTEDOPERATION) failed = true;
    if (!count && !failed) output += L"WICで取得できるメタデータなし\r\n";
    if (failed) output += L"メタデータ読込みエラー（一部または全部）\r\n";
    if (unsupported) output += L"未対応データがあります。\r\n";
    output += L"\r\nこの版のメタデータ対応は暫定です。PNG圧縮テキスト・独自XMP等の完全対応は検証中です。";
    return output;
}
