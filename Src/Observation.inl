#include <richedit.h>
#include <future>
#include <deque>
#include <fstream>
#include <regex>
namespace {
constexpr int ObservationMode=2701;
HWND observationText{},observationMode{},observationStatus{},observationWrapButton{},observationAutoButton{};
std::pair<DWORD,uint64_t> observationProcess{},observationSuppressed{};
bool observationAutoManaged=false;
ULONGLONG observationProcessNext=0;
void ObservationAutoState(const std::vector<std::pair<DWORD,uint64_t>>& processes){
    auto current=processes.size()==1?processes.front():std::pair<DWORD,uint64_t>{};
    if(observationAutoManaged&&current!=observationProcess){SendMessageW(observationMode,CB_SETCURSEL,0,0);observationAutoManaged=false;}
    observationProcess=current;
    if(!app.observationAuto||processes.size()!=1||!current.second)return;
    if(current==observationSuppressed)return;
    if(SendMessageW(observationMode,CB_GETCURSEL,0,0)==0){SendMessageW(observationMode,CB_SETCURSEL,app.observationAutoFrequency,0);observationAutoManaged=true;}
}
std::wstring observationDisplay;
constexpr UINT_PTR ObservationFormatTimer=63;
bool observationTextDirty=false,observationAppearanceDirty=false,observationLatest=false;
HFONT observationFormattedFont=nullptr;
struct ObservationParagraph {LONG start,end;int prefix;int applied=INT_MIN;};
std::vector<ObservationParagraph> observationParagraphs;
bool ObservationVisible(){return app.shellCategory==4&&!app.shellCollapsed&&app.layout!=L"none"&&app.metadataTabs&&TabCtrl_GetCurSel(app.metadataTabs)==(app.mdbEnabled?4:3);}
void ApplyObservationParagraphs(){
 RECT client{};GetClientRect(observationText,&client);auto dc=GetDC(observationText);int dpi=GetDeviceCaps(dc,LOGPIXELSX);ReleaseDC(observationText,dc);
 for(auto& row:observationParagraphs){int offset=app.observationWrap?MulDiv(std::min<int>(row.prefix,std::max(0L,client.right/2)),1440,dpi):0;if(row.applied==offset)continue;
  CHARRANGE range{row.start,row.end};SendMessageW(observationText,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&range));
  PARAFORMAT2 format{};format.cbSize=sizeof(format);format.dwMask=PFM_STARTINDENT|PFM_OFFSET;format.dxStartIndent=0;format.dxOffset=offset;
  SendMessageW(observationText,EM_SETPARAFORMAT,0,reinterpret_cast<LPARAM>(&format));row.applied=offset;
 }
}
int observationFrequency=0;
ULONGLONG observationNext=0;
bool observationReset=true;
struct ObservationResult {std::wstring text,error;};
std::future<ObservationResult> observationFuture;
struct ObservationStore {
    std::deque<std::string> events;
    size_t bytes=0;bool dirty=false;
    fs::path loaded,source;
    uint64_t offset=0;
    std::wstring identity,worldName,worldId;
    std::string unfinished;
};
ObservationStore observationStore;
std::wstring ObservationEscape(std::wstring value){
    std::wstring out;
    for(auto c:value){
        if(c==92)out+=L"\\\\";
        else if(c==13)out+=L"\\r";
        else if(c==10)out+=L"\\n";
        else if(c==L'&')out+=L"\\&";
        else out+=c;
    }
    return out;
}
std::wstring ObservationStamp(stage3::Time time){
    ULARGE_INTEGER n{};n.QuadPart=time*10000;FILETIME file{n.LowPart,n.HighPart};
    SYSTEMTIME utc{},local{};FileTimeToSystemTime(&file,&utc);
    SystemTimeToTzSpecificLocalTime(nullptr,&utc,&local);
    wchar_t text[32]{};
    swprintf_s(text,L"%02u%02u%02u-%02u%02u%02u",local.wYear%100,local.wMonth,local.wDay,local.wHour,local.wMinute,local.wSecond);
    return text;
}
std::wstring ObservationEvent(const std::wstring& line,ObservationStore& store){
    stage3::Event event;
    std::wstring tag,content;
    if(stage3::ParseLogLine(line,event)&&event.time){
        if(event.kind==stage3::Kind::RoomName){store.worldName=event.worldName;return {};}
        if(event.kind==stage3::Kind::Join||event.kind==stage3::Kind::Leave){
            tag=event.kind==stage3::Kind::Join?L"join":L"leave";
            content=ObservationEscape(event.person.name)+L"&"+ObservationEscape(event.person.id);
        }else if(event.kind==stage3::Kind::Room){
            tag=L"world";store.worldId=event.world;
            content=ObservationEscape(store.worldName)+L"&"+ObservationEscape(event.world);store.worldName.clear();
        }else return {};
    }else {
        // Only explicit video loading lines are eligible, not arbitrary URLs in logs.
        auto folded=line;std::transform(folded.begin(),folded.end(),folded.begin(),towlower);
        if(folded.find(L"video")==std::wstring::npos||
           (folded.find(L"load")==std::wstring::npos&&folded.find(L"play")==std::wstring::npos))return {};
        static const std::wregex url(LR"(https?://[^\s"<>]+)",std::regex::icase);
        std::wsmatch match;if(!std::regex_search(line,match,url))return {};
        event.time=stage3::ParseTime(line.substr(0,19));if(!event.time)return {};
        tag=L"movie";content=ObservationEscape(match.str());
    }
    return ObservationStamp(event.time)+L"-"+tag+L"-"+content;
}
void ObservationSafe(const fs::path& p){
    auto attributes=GetFileAttributesW(p.c_str());
    if(attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("Observation path is redirected");
}
void TrimObservation(ObservationStore& store,size_t limit){
    while(store.bytes>limit&&!store.events.empty()){
        store.dirty=true;store.bytes-=store.events.front().size()+2;store.events.pop_front();
    }
}
void SaveObservation(const fs::path& directory,ObservationStore& store,size_t limit){
    TrimObservation(store,limit);
    ObservationSafe(directory.parent_path());ObservationSafe(directory);
    fs::create_directory(directory);
    auto file=store.loaded.empty()?directory/L"events.txt":store.loaded;auto temp=file;temp+=L".tmp";
    ObservationSafe(file);ObservationSafe(temp);
    {std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        for(auto& e:store.events)out<<e<<"\r\n";
        out.flush();if(!out)throw std::runtime_error("Observation write failed");
    }
    if(!MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Observation replace failed");
    store.dirty=false;
}
ObservationResult ReadObservation(fs::path directory,fs::path logs,size_t limit,bool reset,bool enabled,fs::path storageFile={}){
    ObservationResult result;
    try{
        auto& store=observationStore;
        ObservationSafe(directory.parent_path());ObservationSafe(directory);
        auto file=storageFile.empty()?directory/L"events.txt":storageFile;ObservationSafe(file);
        if(store.loaded!=file){
            store={};store.loaded=file;
            std::ifstream input(file,std::ios::binary);std::string line;
            while(std::getline(input,line)){
                if(!line.empty()&&line.back()==13)line.pop_back();
                if(!line.empty()){store.bytes+=line.size()+2;store.events.push_back(std::move(line));TrimObservation(store,limit);}
            }
        }
        if(reset){store.source.clear();store.identity.clear();store.unfinished.clear();store.worldName.clear();}
        bool changed=store.bytes>limit;
        if(enabled){
            auto source=stage3::LatestLog(logs);
            if(!source.empty()){
                HANDLE handle=CreateFileW(source.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
                if(handle==INVALID_HANDLE_VALUE)throw std::runtime_error("VRChat log cannot be opened");
                struct Close{HANDLE h;~Close(){CloseHandle(h);}} close{handle};
                BY_HANDLE_FILE_INFORMATION info{};
                if(!GetFileInformationByHandle(handle,&info))throw std::runtime_error("VRChat log identity unavailable");
                uint64_t length=(uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
                auto identity=source.wstring()+L"|"+std::to_wstring(info.dwVolumeSerialNumber)+L"|"+std::to_wstring(info.nFileIndexHigh)+L"|"+std::to_wstring(info.nFileIndexLow);
                if(store.identity!=identity||length<store.offset){
                    bool first=store.identity.empty();
                    store.identity=identity;store.source=source;store.offset=first&&reset?length:0;store.unfinished.clear();store.worldName.clear();
                }
                LARGE_INTEGER position{};position.QuadPart=store.offset;
                if(!SetFilePointerEx(handle,position,nullptr,FILE_BEGIN))throw std::runtime_error("VRChat log seek failed");
                size_t budget=2*1024*1024;
                char buffer[65536];
                while(store.offset<length&&budget){
                    DWORD count=0,wanted=DWORD(std::min<uint64_t>({sizeof(buffer),length-store.offset,budget}));
                    if(!ReadFile(handle,buffer,wanted,&count,nullptr))throw std::runtime_error("VRChat log read failed");
                    if(!count)break;
                    store.offset+=count;budget-=count;store.unfinished.append(buffer,count);
                    size_t start=0,end;
                    while((end=store.unfinished.find(char(10),start))!=std::string::npos){
                        auto raw=store.unfinished.substr(start,end-start);start=end+1;
                        if(!raw.empty()&&raw.back()==13)raw.pop_back();
                        auto event=ObservationEvent(std::wstring(winrt::to_hstring(raw)),store);
                        if(!event.empty()){auto encoded=winrt::to_string(event);store.bytes+=encoded.size()+2;store.dirty=true;store.events.push_back(std::move(encoded));TrimObservation(store,limit);changed=true;}
                    }
                    store.unfinished.erase(0,start);
                    if(store.unfinished.size()>1024*1024)throw std::runtime_error("VRChat log line too long");
                }
            }else result.error=L"VRChatログが見つかりません。";
        }
        if(changed||store.dirty)SaveObservation(directory,store,limit);
        size_t displayed=0;
        for(auto i=store.events.rbegin();i!=store.events.rend()&&displayed<2000;++i,++displayed){
            auto row=std::wstring(winrt::to_hstring(*i));
            if(row.size()<21)continue;
            auto separator=row.find(L'-',14);
            if(separator==std::wstring::npos)continue;
            result.text+=row.substr(7,2)+L":"+row.substr(9,2)+L":"+row.substr(11,2)+L" "+row.substr(14,separator-14)+L" "+row.substr(separator+1)+L"\r\n";
            if(result.text.size()>500000)break;
        }
    }catch(const winrt::hresult_error& e){result.error=std::wstring(e.message());}
    catch(const std::exception& e){result.error=std::wstring(winrt::to_hstring(e.what()));}
    return result;
}

COLORREF ObservationTagColor(const std::wstring& tag){
    auto& colors=app.observationColors[app.darkTheme?1:0];
    if(tag==L"join")return colors[5];
    if(tag==L"leave")return colors[6];
    if(tag==L"world")return colors[7];
    if(tag==L"movie")return colors[8];
    return colors[9];
}
void ObservationColor(LONG start,LONG end,COLORREF color){
    CHARRANGE range{start,end};
    SendMessageW(observationText,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&range));
    CHARFORMAT2W format{};format.cbSize=sizeof(format);format.dwMask=CFM_COLOR;format.crTextColor=color;
    SendMessageW(observationText,EM_SETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
}
void FormatObservation(const std::wstring& text){
    auto& colors=app.observationColors[app.darkTheme?1:0];
    ObservationColor(0,LONG(text.size()),colors[2]);
    observationParagraphs.clear();
    static const std::wregex urls(LR"(https?://[^\s<>""]+)",std::regex::icase);
    static const std::wregex ids(LR"(usr_[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12})");
    for(size_t start=0;start<text.size();){
        auto end=text.find(wchar_t(13),start);if(end==std::wstring::npos)end=text.size();
        auto tagEnd=text.find(L' ',start+9);
        if(tagEnd<end&&tagEnd>=start+9){
            ObservationColor(LONG(start),LONG(start+8),colors[1]);
            auto tag=text.substr(start+9,tagEnd-start-9);
            ObservationColor(LONG(start+9),LONG(tagEnd),ObservationTagColor(tag));
            auto content=text.substr(tagEnd+1,end-tagEnd-1);
            for(std::wsregex_iterator it(content.begin(),content.end(),ids),last;it!=last;++it)
                ObservationColor(LONG(tagEnd+1+it->position()),LONG(tagEnd+1+it->position()+it->length()),colors[4]);
            // Apply URLs last, so URL coloring also covers embedded user IDs.
            for(std::wsregex_iterator it(content.begin(),content.end(),urls),last;it!=last;++it)
                ObservationColor(LONG(tagEnd+1+it->position()),LONG(tagEnd+1+it->position()+it->length()),colors[3]);
            observationParagraphs.push_back({LONG(start),LONG(end),UiTextWidth(text.substr(start,tagEnd-start+1))});
        }
        start=end+1;
    }
}
void RenderObservationNow(const std::wstring& display,bool latest){
    POINT point{};LONG anchor=LONG(SendMessageW(observationText,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&point)));
    CHARRANGE selected{};SendMessageW(observationText,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selected));
    observationDisplay=display;
    auto text=display;
    for(size_t p=0;(p=text.find(L"\r\n",p))!=std::wstring::npos;)text.replace(p,2,L"\r");
    SendMessageW(observationText,WM_SETREDRAW,FALSE,0);
    SETTEXTEX settings{ST_DEFAULT,1200};
    SendMessageW(observationText,EM_SETTEXTEX,reinterpret_cast<WPARAM>(&settings),reinterpret_cast<LPARAM>(text.c_str()));
    FormatObservation(text);ApplyObservationParagraphs();observationFormattedFont=UiFont();
    CHARRANGE target{latest?0:std::min(anchor,LONG(text.size())),latest?0:std::min(anchor,LONG(text.size()))};
    SendMessageW(observationText,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&target));
    SendMessageW(observationText,EM_SCROLLCARET,0,0);
    if(!latest){
        auto line=SendMessageW(observationText,EM_EXLINEFROMCHAR,0,target.cpMin);
        auto first=SendMessageW(observationText,EM_GETFIRSTVISIBLELINE,0,0);
        SendMessageW(observationText,EM_LINESCROLL,0,line-first);
        SendMessageW(observationText,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&selected));
    }
    SendMessageW(observationText,WM_SETREDRAW,TRUE,0);InvalidateRect(observationText,nullptr,TRUE);
}
void RenderObservation(const std::wstring& display,bool latest){
 observationDisplay=display;observationTextDirty=true;observationLatest=observationLatest||latest;
 if(!ObservationVisible())return;
 RenderObservationNow(observationDisplay,observationLatest);observationTextDirty=observationAppearanceDirty=observationLatest=false;
}
void UpdateObservationWrap(bool final=false){
 if(!ObservationVisible()){KillTimer(app.side,ObservationFormatTimer);return;}
 if(!final&&(app.draggingSplitter||app.sizingWindow)){SetTimer(app.side,ObservationFormatTimer,120,nullptr);return;}
 KillTimer(app.side,ObservationFormatTimer);
 static int targetMode=-1;int mode=app.observationWrap?1:0;
 RECT client{};GetClientRect(observationText,&client);auto dc=GetDC(observationText);int dpi=GetDeviceCaps(dc,LOGPIXELSX);ReleaseDC(observationText,dc);
 bool paragraphsChanged=std::any_of(observationParagraphs.begin(),observationParagraphs.end(),[&](auto& row){return row.applied!=(mode?MulDiv(std::min<int>(row.prefix,std::max(0L,client.right/2)),1440,dpi):0);});
 if(mode==targetMode&&!paragraphsChanged)return;
 CHARRANGE selected{};SendMessageW(observationText,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selected));
 POINT point{};LONG anchor=LONG(SendMessageW(observationText,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&point)));
 SendMessageW(observationText,WM_SETREDRAW,FALSE,0);
 if(mode!=targetMode){SendMessageW(observationText,EM_SETTARGETDEVICE,0,mode?0:1);ShowScrollBar(observationText,SB_HORZ,mode?FALSE:TRUE);targetMode=mode;}
 SetWindowTextW(observationWrapButton,L"折り返し");SendMessageW(observationWrapButton,BM_SETCHECK,app.observationWrap?BST_CHECKED:BST_UNCHECKED,0);
 ApplyObservationParagraphs();
 auto line=SendMessageW(observationText,EM_EXLINEFROMCHAR,0,anchor);auto first=SendMessageW(observationText,EM_GETFIRSTVISIBLELINE,0,0);
 SendMessageW(observationText,EM_LINESCROLL,0,line-first);SendMessageW(observationText,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&selected));
 SendMessageW(observationText,WM_SETREDRAW,TRUE,0);InvalidateRect(observationText,nullptr,FALSE);
}

}
void CreateObservation(){
    TCITEMW tab{};tab.mask=TCIF_TEXT;tab.pszText=const_cast<wchar_t*>(L"観測");
    TabCtrl_InsertItem(app.metadataTabs,TabCtrl_GetItemCount(app.metadataTabs),&tab);
    observationMode=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS,0,0,140,180,app.side,reinterpret_cast<HMENU>(INT_PTR(ObservationMode)),GetModuleHandleW(nullptr),nullptr);
    for(auto label:{L"オフ",L"標準（10秒）",L"高（2秒）"})SendMessageW(observationMode,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
    SendMessageW(observationMode,CB_SETCURSEL,0,0);
    observationText=CreateWindowExW(WS_EX_CLIENTEDGE,MSFTEDIT_CLASS,L"",WS_CHILD|WS_VISIBLE|ES_MULTILINE|ES_READONLY|WS_VSCROLL|WS_HSCROLL|WS_TABSTOP,0,0,1,1,app.side,reinterpret_cast<HMENU>(INT_PTR(2702)),GetModuleHandleW(nullptr),nullptr);
    observationStatus=CreateWindowExW(0,L"STATIC",L"停止",WS_CHILD|WS_VISIBLE,0,0,1,1,app.side,nullptr,GetModuleHandleW(nullptr),nullptr);
    observationWrapButton=CreateWindowExW(0,L"BUTTON",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX|BS_PUSHLIKE,0,0,1,1,app.side,reinterpret_cast<HMENU>(INT_PTR(2703)),GetModuleHandleW(nullptr),nullptr);
    observationAutoButton=CreateWindowExW(0,L"BUTTON",L"VRChat起動時に観測",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,0,0,1,1,app.side,reinterpret_cast<HMENU>(INT_PTR(2704)),GetModuleHandleW(nullptr),nullptr);
    SendMessageW(observationText,EM_EXLIMITTEXT,0,600000);
    SendMessageW(observationText,EM_SETBKGNDCOLOR,0,ThemeBackground());
    UpdateObservationWrap();
    SendMessageW(observationAutoButton,BM_SETCHECK,app.observationAuto?BST_CHECKED:BST_UNCHECKED,0);
    for(auto h:{observationMode,observationAutoButton,observationWrapButton,observationText,observationStatus})SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);
}
void LayoutObservation(RECT page,bool visible){
    if(!visible){KillTimer(app.side,ObservationFormatTimer);for(auto h:{observationMode,observationAutoButton,observationWrapButton,observationText,observationStatus})ShowWindow(h,SW_HIDE);return;}
    int header=UiControlHeight(),width=std::max(1L,page.right-page.left),gap=4;
    int needed=std::max(130,UiTextWidth(L"標準（10秒）")+24)+std::max(130,UiTextWidth(L"VRChat起動時に観測")+16)+std::max(130,UiTextWidth(L"折り返し")+16)+8;
    bool narrow=width<needed;bool paired=width>=UiTextWidth(L"VRChat起動時に観測")+UiTextWidth(L"折り返し")+36;int rows=narrow?(paired?2:3):1;
    if(narrow){MoveWindow(observationMode,page.left,page.top,width,200,FALSE);int autoWidth=paired?(width-gap)/2:width;MoveWindow(observationAutoButton,page.left,page.top+header+gap,autoWidth,header,FALSE);MoveWindow(observationWrapButton,paired?page.left+autoWidth+gap:page.left,page.top+(header+gap)*(paired?1:2),paired?width-autoWidth-gap:width,header,FALSE);}
    else{int first=std::max(130,UiTextWidth(L"標準（10秒）")+24),second=std::max(130,UiTextWidth(L"VRChat起動時に観測")+16);MoveWindow(observationMode,page.left,page.top,first,200,FALSE);MoveWindow(observationAutoButton,page.left+first+gap,page.top,second,header,FALSE);MoveWindow(observationWrapButton,page.left+first+second+gap*2,page.top,width-first-second-gap*2,header,FALSE);}
    int statusTop=page.top+(header+gap)*rows;
    int statusHeight=UiLineHeight()+4;
    MoveWindow(observationStatus,page.left,statusTop,width,statusHeight,FALSE);
    MoveWindow(observationText,page.left,statusTop+statusHeight+3,width,std::max(1L,page.bottom-statusTop-statusHeight-3),FALSE);
    if(observationTextDirty||observationAppearanceDirty||observationFormattedFont!=UiFont()){RenderObservationNow(observationDisplay,observationLatest);observationTextDirty=observationAppearanceDirty=observationLatest=false;}
    UpdateObservationWrap();
    SendMessageW(observationAutoButton,BM_SETCHECK,app.observationAuto?BST_CHECKED:BST_UNCHECKED,0);
    for(auto h:{observationMode,observationAutoButton,observationWrapButton,observationText,observationStatus}){ShowWindow(h,visible?SW_SHOW:SW_HIDE);if(visible)SetWindowPos(h,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);}
}
bool ObservationCommand(WPARAM command){
    if(LOWORD(command)==2704&&HIWORD(command)==BN_CLICKED){app.observationAuto=!app.observationAuto;observationSuppressed={};observationProcessNext=0;if(!app.observationAuto)observationAutoManaged=false;SendMessageW(observationAutoButton,BM_SETCHECK,app.observationAuto?BST_CHECKED:BST_UNCHECKED,0);SaveSettings();return true;}
    if(LOWORD(command)==ObservationMode&&HIWORD(command)==CBN_SELCHANGE){int mode=int(SendMessageW(observationMode,CB_GETCURSEL,0,0));if(!mode)observationSuppressed=observationProcess;else{app.observationAutoFrequency=mode;observationSuppressed={};SaveSettings();}observationAutoManaged=false;return true;}
    if(LOWORD(command)!=2703||HIWORD(command)!=BN_CLICKED)return false;
    app.observationWrap=SendMessageW(observationWrapButton,BM_GETCHECK,0,0)==BST_CHECKED;
    UpdateObservationWrap();SaveSettings();return true;
}
void RefreshObservationAppearance(){
    if(!observationText)return;
    SendMessageW(observationText,EM_SETBKGNDCOLOR,0,ThemeBackground());
    observationAppearanceDirty=true;
    if(ObservationVisible()){RenderObservationNow(observationDisplay,observationLatest);observationTextDirty=observationAppearanceDirty=observationLatest=false;}
}
void ObservationTick(){
    if(!observationMode||app.closing)return;
    if(GetTickCount64()>=observationProcessNext&&NormalApplicationLaunch()){observationProcessNext=GetTickCount64()+2000;try{auto processes=stage3::ObservationProcesses();ObservationAutoState(processes);if(app.observationAuto&&processes.size()>1)SetWindowTextW(observationStatus,L"複数VRChat：自動開始保留");}catch(...){SetWindowTextW(observationStatus,L"VRChat検出待ち");}}
    int mode=int(SendMessageW(observationMode,CB_GETCURSEL,0,0));
    if(mode!=observationFrequency){if(!mode||!observationFrequency)observationReset=true;observationFrequency=mode;observationNext=0;}
    if(observationFuture.valid()){
        if(observationFuture.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        ObservationResult result;
        try{result=observationFuture.get();}
        catch(const winrt::hresult_error& e){SetWindowTextW(observationStatus,e.message().c_str());return;}
        catch(const std::exception& e){SetWindowTextW(observationStatus,std::wstring(winrt::to_hstring(e.what())).c_str());return;}
        if(!result.error.empty())SetWindowTextW(observationStatus,result.error.c_str());
        else SetWindowTextW(observationStatus,mode?L"観測中":L"停止");
        if((!result.text.empty()||result.error.empty())&&observationDisplay!=result.text)RenderObservation(result.text,true);
    }
    static int previousCapacity=-1;
    if(!mode&&previousCapacity==app.observationMB)return;
    if(GetTickCount64()<observationNext&&previousCapacity==app.observationMB)return;
    try{
        auto logs=mode?stage3::ObservationLogFolder():std::wstring{};
        auto storageFile=ObservationDataFile(AppDirectory());
        auto directory=storageFile.parent_path();
        bool reset=observationReset;observationReset=false;previousCapacity=app.observationMB;
        observationNext=GetTickCount64()+(mode==2?2000:10000);
        auto limit=size_t(app.observationMB)*1000000;
        observationFuture=std::async(std::launch::async,[directory,logs,limit,reset,mode,storageFile]{return ReadObservation(directory,logs,limit,reset,mode!=0,storageFile);});
    }catch(const winrt::hresult_error& e){SetWindowTextW(observationStatus,e.message().c_str());}
    catch(const std::exception& e){SetWindowTextW(observationStatus,std::wstring(winrt::to_hstring(e.what())).c_str());}
}
void StopObservation(){if(observationFuture.valid()){try{observationFuture.get();}catch(...){}}}
#ifdef KUNI_ENABLE_TESTS
#include "Tests/ObservationTests.inl"
#endif
