#include "ViewerRuntime.h"
#include "CacheExchange.h"
#include <shobjidl.h>
#include <uxtheme.h>
#include <thread>
namespace {
constexpr int RootEdit=4001,RootBrowse=4002,PackEdit=4003,PackBrowse=4004,Disk=4005,Mdb=4006,Names=4007,Intro=4008,RootLabel=4009,PackLabel=4010,Phase=4011,Progress=4012,Report=4013,Preview=4014,Find=4015,Export=4101,Import=4102;
HWND exchangeWindow=nullptr;bool closeMain=false;
struct ExchangeUiState {
    CacheExchangeProgress progress;std::thread worker;std::atomic<bool> ready{false};
    bool busy=false,closeRequested=false;int action=0,scroll=0;std::wstring result;
    std::function<void(HWND)> inspect;std::exception_ptr error;
};
bool Checked(HWND h,int id){return IsDlgButtonChecked(h,id)==BST_CHECKED;}
std::wstring Choose(HWND owner,bool folder,bool save){
    ComPtr<IFileDialog> dialog;
    if(save){ComPtr<IFileSaveDialog> value;winrt::check_hresult(CoCreateInstance(CLSID_FileSaveDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&value)));dialog=value;}
    else {ComPtr<IFileOpenDialog> value;winrt::check_hresult(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&value)));dialog=value;}
    DWORD flags=0;winrt::check_hresult(dialog->GetOptions(&flags));winrt::check_hresult(dialog->SetOptions(flags|FOS_FORCEFILESYSTEM|(folder?FOS_PICKFOLDERS:FOS_PATHMUSTEXIST)));
    if(!folder){COMDLG_FILTERSPEC types[]{{L"キャッシュZIP",L"*.zip"},{L"大容量キャッシュパック",L"*.kpecache"}};winrt::check_hresult(dialog->SetFileTypes(2,types));winrt::check_hresult(dialog->SetDefaultExtension(L"zip"));if(save)dialog->SetFileName(L"CacheExport.zip");}
    if(dialog->Show(owner)==HRESULT_FROM_WIN32(ERROR_CANCELLED))return L"";
    ComPtr<IShellItem> item;winrt::check_hresult(dialog->GetResult(&item));PWSTR path=nullptr;winrt::check_hresult(item->GetDisplayName(SIGDN_FILESYSPATH,&path));std::wstring result=path;CoTaskMemFree(path);
    if(save){UINT selected=1;dialog->GetFileTypeIndex(&selected);if(selected==2)result=fs::path(result).replace_extension(L".kpecache").wstring();}
    return result;
}
void Layout(HWND h){
    auto s=reinterpret_cast<ExchangeUiState*>(GetWindowLongPtrW(h,DWLP_USER));if(!s||!GetDlgItem(h,Report))return;
    RECT r{};GetClientRect(h,&r);int width=r.right,height=r.bottom,line=UiLineHeight()+4,control=UiControlHeight(),footer=control+20,viewport=std::max(1,height-footer);
    auto measure=[&](int id,int contentWidth){auto text=Text(GetDlgItem(h,id));RECT bounds{0,0,std::max(1,contentWidth),0};HDC dc=GetDC(h);auto old=SelectObject(dc,UiFont());DrawTextW(dc,text.c_str(),int(text.size()),&bounds,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);SelectObject(dc,old);ReleaseDC(h,dc);return std::max(line,int(bounds.bottom)+4);};
    bool stacked=width<640||app.fontPt>=16;int optionsHeight=stacked?control*3+8:control;
    int intro=measure(Intro,width-28),rootLabel=measure(RootLabel,width-28),packLabel=measure(PackLabel,width-28),findHeight=std::max(control,measure(Find,width-52));
    int phaseHeight=line*(stacked?2:1);
    int fixed=8+intro+8+rootLabel+control+10+packLabel+control+10+optionsHeight+6+findHeight+8+control+8+phaseHeight+24;
    int reportHeight=std::max(1,std::min(std::max(line*6,viewport-fixed-10),std::max(1,viewport-10))),total=fixed+reportHeight+10;
    s->scroll=std::clamp(s->scroll,0,std::max(0,total-viewport));SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS};info.nMax=total-1;info.nPage=viewport;info.nPos=s->scroll;SetScrollInfo(h,SB_VERT,&info,TRUE);
    auto place=[&](int id,int x,int top,int w,int tall){auto child=GetDlgItem(h,id);top-=s->scroll;MoveWindow(child,x,top,std::max(1,w),tall,TRUE);ShowWindow(child,top>=0&&top+tall<=viewport?SW_SHOW:SW_HIDE);};
    int y=8;place(Intro,14,y,width-28,intro);y+=intro+8;
    place(RootLabel,14,y,width-28,rootLabel);y+=rootLabel;place(RootEdit,14,y,width-140,control);place(RootBrowse,width-114,y,100,control);y+=control+10;
    place(PackLabel,14,y,width-28,packLabel);y+=packLabel;place(PackEdit,14,y,width-140,control);place(PackBrowse,width-114,y,100,control);y+=control+10;
    if(stacked){place(Disk,14,y,width-28,control);place(Mdb,14,y+control+4,width-28,control);place(Names,14,y+control*2+8,width-28,control);}
    else{int first=std::max(120,(width-28)/3);place(Disk,14,y,first,control);place(Mdb,14+first,y,76,control);place(Names,94+first,y,width-first-108,control);}
    y+=optionsHeight+6;place(Find,14,y,width-28,findHeight);y+=findHeight+8;
    place(Preview,14,y,width-28,control);y+=control+8;place(Phase,14,y,width-28,phaseHeight);y+=phaseHeight;place(Progress,14,y,width-28,18);y+=24;place(Report,14,y,width-28,reportHeight);
    int button=(width-56)/3;MoveWindow(GetDlgItem(h,Export),14,height-control-10,button,control,TRUE);MoveWindow(GetDlgItem(h,Import),28+button,height-control-10,button,control,TRUE);MoveWindow(GetDlgItem(h,IDCANCEL),42+button*2,height-control-10,button,control,TRUE);
}
void RevealReport(HWND h,ExchangeUiState& state){state.scroll=INT_MAX;Layout(h);}

void Reset(CacheExchangeProgress& p){p.cancel=false;p.done=0;p.total=0;p.entries=0;p.disk=0;p.mdb=0;p.names=0;p.kept=0;p.missing=0;p.mismatch=0;p.skipped=0;p.errors=0;p.Phase(L"準備しています");}
void Cancel(HWND h,ExchangeUiState& s){s.progress.cancel=true;if(s.worker.joinable())CancelSynchronousIo(s.worker.native_handle());SetDlgItemTextW(h,IDCANCEL,L"中止待ち…");}
void Start(HWND h,ExchangeUiState& s,int action){
    CacheExchangeOptions options;options.photos=Text(GetDlgItem(h,RootEdit));options.package=Text(GetDlgItem(h,PackEdit));options.disk=Checked(h,Disk);options.mdb=Checked(h,Mdb);options.names=Checked(h,Names);options.findByName=Checked(h,Find);
    if(options.photos.empty())throw std::runtime_error("写真フォルダーを選択してください。");
    if(!options.disk&&!options.mdb&&!options.names)throw std::runtime_error("対象データを選択してください。");
    if(action==Import&&((options.disk&&!app.diskCache)||(options.mdb&&!app.mdbEnabled)))throw std::runtime_error("取込み先が無効です。キャッシュ設定で対象を有効にして適用した後、開き直してください。");
    if(options.package.empty()){auto chosen=Choose(h,false,action==Export);if(chosen.empty())return;options.package=chosen;SetDlgItemTextW(h,PackEdit,chosen.c_str());}
    options.work=AppDirectory()/L"Data"/L"CacheExchange";
    s.action=action;s.result.clear();s.ready=false;Reset(s.progress);auto names=options.names&&action==Export?app.idNames.Snapshot():IdNameTable{};
    s.worker=std::thread([&s,options,names]{
        auto init=RoInitialize(RO_INIT_MULTITHREADED);
        try{
            winrt::check_hresult(init);s.progress.Check();
    auto data=options.work.parent_path();if(!fs::exists(data))fs::create_directory(data);
    auto flags=GetFileAttributesW(data.c_str());if(flags==INVALID_FILE_ATTRIBUTES||(flags&FILE_ATTRIBUTE_REPARSE_POINT))throw std::runtime_error("作業フォルダーを使用できません。");
    if(!fs::exists(options.work))fs::create_directory(options.work);
            if(s.action==Export)ExportCachePackage(options,app.disk,app.mdb,names,s.progress);
            else ImportCachePackage(options,app.disk,app.mdb,&app.idNames,s.progress,s.action==Preview);
            s.result=(s.action==Preview?L"確認結果（取込み候補。容量・既存項目は実行時に再判定）\r\n":s.action==Export?L"書き出し完了\r\n":L"取り込み完了\r\n")+s.progress.Summary();
        }catch(const std::exception& e){s.result=(s.progress.cancel?std::wstring(s.action==Import?L"中止しました。取込み済みの項目は保持されます。\r\n":L"中止しました。以下は途中までの処理件数です。\r\n"):winrt::to_hstring(e.what()).c_str()+std::wstring(L"\r\n"))+s.progress.Summary();}
        catch(...){s.result=(s.progress.cancel?L"中止しました。\r\n":L"処理に失敗しました。\r\n")+s.progress.Summary();}
        if(SUCCEEDED(init))RoUninitialize();s.ready=true;
    });
    s.busy=true;
    for(int id:{RootEdit,RootBrowse,PackEdit,PackBrowse,Disk,Mdb,Names,Find,Preview,Export,Import})EnableWindow(GetDlgItem(h,id),FALSE);
    SetDlgItemTextW(h,IDCANCEL,L"中止");SetDlgItemTextW(h,Report,L"処理中です。写真は変更しません。");RevealReport(h,s);

}
INT_PTR CALLBACK Dialog(HWND h,UINT message,WPARAM wp,LPARAM lp){
    auto s=reinterpret_cast<ExchangeUiState*>(GetWindowLongPtrW(h,DWLP_USER));
    if(message==WM_INITDIALOG){
        s=reinterpret_cast<ExchangeUiState*>(lp);SetWindowLongPtrW(h,DWLP_USER,lp);exchangeWindow=h;ApplyUiFont(h);
        auto add=[&](const wchar_t* type,const wchar_t* text,DWORD style,int id){auto child=CreateWindowExW(0,type,text,WS_CHILD|WS_VISIBLE|style,0,0,100,25,h,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);return child;};
        add(L"STATIC",L"写真フォルダーを基準にキャッシュだけを持ち出します。AB・観測ログ・設定は含みません。取り込みはSHAで照合し、既存項目と容量設定を優先します。旧データは原画像を読み直す場合があります。パックは暗号化しません。",0,Intro);
        add(L"STATIC",L"写真フォルダー（サブフォルダーを含む／取込先もここを基準）",0,RootLabel);
        add(L"EDIT",app.folder.c_str(),ES_AUTOHSCROLL|WS_BORDER|WS_TABSTOP,RootEdit);add(L"BUTTON",L"選択…",WS_TABSTOP,RootBrowse);
        add(L"STATIC",L"パック（書出し先／取込元：ZIP または KPECACHE）",0,PackLabel);
        add(L"EDIT",L"",ES_AUTOHSCROLL|WS_BORDER|WS_TABSTOP,PackEdit);add(L"BUTTON",L"参照…",WS_TABSTOP,PackBrowse);
        add(L"BUTTON",L"ディスク",BS_AUTOCHECKBOX|WS_TABSTOP,Disk);CheckDlgButton(h,Disk,BST_CHECKED);
        add(L"BUTTON",L"MDB",BS_AUTOCHECKBOX|WS_TABSTOP,Mdb);CheckDlgButton(h,Mdb,app.mdbEnabled?BST_CHECKED:BST_UNCHECKED);
        add(L"BUTTON",L"ID・表示名（全件）",BS_AUTOCHECKBOX|WS_TABSTOP,Names);
        add(L"BUTTON",L"相対パスにない写真を、選択フォルダー内の同名から探す（取込・確認）",BS_AUTOCHECKBOX|BS_MULTILINE|WS_TABSTOP,Find);
        add(L"BUTTON",L"内容と対応画像を確認",WS_TABSTOP,Preview);add(L"STATIC",L"対象と写真フォルダー、パックを選択してください。",0,Phase);
        add(PROGRESS_CLASSW,L"",0,Progress);add(L"EDIT",L"書出し：対象の保持済みキャッシュを持ち出します。\r\n取込み：移行先の写真フォルダーとパックを選びます。\r\n4GiB以上はKPECACHEを使用してください。",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|WS_BORDER|WS_TABSTOP,Report);
        add(L"BUTTON",L"書き出し",WS_TABSTOP,Export);add(L"BUTTON",L"取り込み",WS_TABSTOP,Import);add(L"BUTTON",L"閉じる",WS_TABSTOP,IDCANCEL);
        RECT size{0,0,760,570};AdjustWindowRectEx(&size,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,0);SetWindowPos(h,nullptr,0,0,size.right-size.left,size.bottom-size.top,SWP_NOMOVE|SWP_NOZORDER);
        ApplyDialogTheme(h);SetWindowTheme(GetDlgItem(h,Progress),L"",L"");SendDlgItemMessageW(h,Progress,PBM_SETBKCOLOR,0,ThemeBackground());SendDlgItemMessageW(h,Progress,PBM_SETBARCOLOR,0,RGB(0,120,215));Layout(h);SetTimer(h,1,100,nullptr);if(s->inspect)SetTimer(h,2,150,nullptr);return TRUE;
    }
    if(message==WM_GETMINMAXINFO){RECT r{0,0,480+GetSystemMetrics(SM_CXVSCROLL),320};AdjustWindowRectEx(&r,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE,0);reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={r.right-r.left,r.bottom-r.top};return TRUE;}
    if(message==WM_SIZE){Layout(h);return TRUE;}
    if(s&&(message==WM_VSCROLL||message==WM_MOUSEWHEEL)){
        SCROLLINFO info{sizeof(info),SIF_ALL};GetScrollInfo(h,SB_VERT,&info);int next=info.nPos;
        if(message==WM_MOUSEWHEEL)next-=GET_WHEEL_DELTA_WPARAM(wp)/WHEEL_DELTA*(UiLineHeight()+8)*3;
        else switch(LOWORD(wp)){case SB_TOP:next=0;break;case SB_BOTTOM:next=info.nMax;break;case SB_LINEUP:next-=UiLineHeight()+8;break;case SB_LINEDOWN:next+=UiLineHeight()+8;break;case SB_PAGEUP:next-=info.nPage;break;case SB_PAGEDOWN:next+=info.nPage;break;case SB_THUMBTRACK:case SB_THUMBPOSITION:next=info.nTrackPos;break;}
        s->scroll=std::clamp(next,0,std::max(0,info.nMax-int(info.nPage)+1));Layout(h);return TRUE;
    }
    if(message==WM_TIMER&&s){
        if(wp==2){KillTimer(h,2);try{s->inspect(h);}catch(...){s->error=std::current_exception();EndDialog(h,IDCANCEL);}return TRUE;}
        if(s->busy){auto total=s->progress.total.load(),done=s->progress.done.load();SetDlgItemTextW(h,Phase,(s->progress.Phase()+L"  "+std::to_wstring(done)+(total?L" / "+std::to_wstring(total):L"")).c_str());SendDlgItemMessageW(h,Progress,PBM_SETRANGE32,0,100);SendDlgItemMessageW(h,Progress,PBM_SETPOS,total?WPARAM(std::min<uint64_t>(100,done*100/total)):0,0);
            if(s->ready){s->worker.join();s->busy=false;SetDlgItemTextW(h,Report,s->result.c_str());RevealReport(h,*s);SetDlgItemTextW(h,Phase,L"完了。詳細は下欄を確認してください。");SetDlgItemTextW(h,IDCANCEL,L"閉じる");for(int id:{RootEdit,RootBrowse,PackEdit,PackBrowse,Disk,Mdb,Names,Find,Preview,Export,Import})EnableWindow(GetDlgItem(h,id),TRUE);
                if(s->action==Import){RefreshMdbIdLabels();app.cache.Clear();if(app.thumbs)ApplyThumbnailSize(true);}
                if(s->closeRequested){EndDialog(h,IDCANCEL);return TRUE;}
            }
        }return TRUE;
    }
    if(s&&(message==WM_CLOSE||(message==WM_COMMAND&&LOWORD(wp)==IDCANCEL))){if(s->busy){s->closeRequested=message==WM_CLOSE;Cancel(h,*s);}else EndDialog(h,IDCANCEL);return TRUE;}
    if(message==WM_COMMAND&&s&&!s->busy){try{switch(LOWORD(wp)){
        case RootBrowse:{auto path=Choose(h,true,false);if(!path.empty())SetDlgItemTextW(h,RootEdit,path.c_str());break;}
        case PackBrowse:{auto path=Choose(h,false,false);if(!path.empty())SetDlgItemTextW(h,PackEdit,path.c_str());break;}
        case Export:case Import:case Preview:Start(h,*s,LOWORD(wp));break;
    }}catch(const std::exception& e){SetDlgItemTextW(h,Report,winrt::to_hstring(e.what()).c_str());RevealReport(h,*s);}catch(...){SetDlgItemTextW(h,Report,L"入力・保存先を確認してください。");RevealReport(h,*s);}return TRUE;}
    if(message==WM_NOTIFY){SetWindowLongPtrW(h,DWLP_MSGRESULT,ThemeNotify(reinterpret_cast<NMHDR*>(lp)));return TRUE;}
    if(message==WM_DRAWITEM&&ThemeDrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(lp)))return TRUE;
    if(message==WM_THEMECHANGED||message==WM_SYSCOLORCHANGE){ApplyDialogTheme(h);return TRUE;}
    if(message==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);FillRect(reinterpret_cast<HDC>(wp),&r,ThemeBrush());return TRUE;}
    if(message==WM_CTLCOLORSTATIC||message==WM_CTLCOLOREDIT||message==WM_CTLCOLORLISTBOX||message==WM_CTLCOLORBTN)return ThemeControlColor(reinterpret_cast<HDC>(wp),reinterpret_cast<HWND>(lp));
    return FALSE;
}
}
void ShowCacheExchange(HWND owner,const std::function<void(HWND)>& inspect){
    if(exchangeWindow)return;ExchangeUiState state;state.inspect=inspect;
    struct Template{DLGTEMPLATE d;WORD menu,cls;wchar_t title[20];}t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_VSCROLL|WS_CLIPCHILDREN|DS_MODALFRAME|DS_CENTER,0,0,0,0,400,300},0,0,L"キャッシュの共有・持出し"};
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.d,owner,Dialog,reinterpret_cast<LPARAM>(&state));exchangeWindow=nullptr;
    if(state.worker.joinable()){state.progress.cancel=true;CancelSynchronousIo(state.worker.native_handle());state.worker.join();}
    if(closeMain){closeMain=false;PostMessageW(app.window,WM_CLOSE,0,0);}if(state.error)std::rethrow_exception(state.error);
}
bool CloseCacheExchange(){if(!exchangeWindow)return true;closeMain=true;SendMessageW(exchangeWindow,WM_CLOSE,0,0);return false;}
