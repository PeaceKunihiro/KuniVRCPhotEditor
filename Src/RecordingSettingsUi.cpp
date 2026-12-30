#include "ViewerRuntime.h"
#include "PhotoMonitorInternal.h"
#include "V048Features.h"

namespace stage3 {
namespace {
class PauseAutomaticRecording {
    const bool previous = SetMonitorDialogOpen(true);
public:
    ~PauseAutomaticRecording() { SetMonitorDialogOpen(previous); }
};

struct DialogState {
#ifdef KUNI_ENABLE_TESTS
bool fixture=false,fixtureOk=false;std::function<void(HWND)> capture;
#endif
Config config;HWND automatic{},steam{},users{},groups{},highDisplay{},mdbAutomatic{};HWND edits[5]{},record{},status{},list{},toggle{};};
std::wstring Choose(HWND owner,bool file){ComPtr<IFileOpenDialog> dialog;winrt::check_hresult(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)));DWORD options{};dialog->GetOptions(&options);dialog->SetOptions(options|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|(file?FOS_FILEMUSTEXIST:FOS_PICKFOLDERS));if(FAILED(dialog->Show(owner)))return {};ComPtr<IShellItem> item;dialog->GetResult(&item);PWSTR p{};winrt::check_hresult(item->GetDisplayName(SIGDN_FILESYSPATH,&p));std::wstring path(p);CoTaskMemFree(p);return path;}
INT_PTR CALLBACK Dialog(HWND h,UINT message,WPARAM wp,LPARAM lp){auto d=reinterpret_cast<DialogState*>(GetWindowLongPtrW(h,DWLP_USER));
    if(message==WM_INITDIALOG){ApplyUiFont(h);d=reinterpret_cast<DialogState*>(lp);SetWindowLongPtrW(h,DWLP_USER,lp);SetWindowTextW(h,L"記録設定");auto control=[&](const wchar_t* cls,const wchar_t* text,DWORD style,int x,int y,int w,int height,int id){auto c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,x,y,w,height,h,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);return c;};
        const wchar_t* labels[]{L"ログフォルダー",L"対象セッションのログ",L"写真フォルダー（再帰）",L"出力フォルダー"};std::wstring values[]{d->config.logFolder,d->config.selectedLog,d->config.photoFolder,d->config.outputFolder};
        for(int i=0;i<3;++i){control(L"STATIC",labels[i],0,10,10+34*i,158,24,0);d->edits[i]=control(L"EDIT",values[i].c_str(),WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL|(i==1?ES_READONLY:0),170,8+34*i,430,26,100+i);if(i!=1)control(L"BUTTON",L"選択…",WS_TABSTOP,610,8+34*i,76,26,110+i);}
        control(L"STATIC",L"F12／日時なし画像フォルダー",0,10,112,158,24,0);d->steam=control(L"EDIT",d->config.steamFolder.c_str(),WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL,170,110,430,26,105);control(L"BUTTON",L"選択…",WS_TABSTOP,610,110,76,26,115);
        control(L"STATIC",L"対象VRChat PID（0=単一起動）",0,10,145,270,24,0);d->edits[4]=control(L"EDIT",std::to_wstring(d->config.processId).c_str(),WS_BORDER|ES_NUMBER|WS_TABSTOP,290,142,120,26,104);
        control(L"STATIC",L"自動開始とOCRは［設定］→［記録・OCR］で設定",0,10,176,675,28,0);
        d->users=control(L"BUTTON",L"ユーザーIDも保存する",BS_AUTOCHECKBOX|WS_TABSTOP,10,206,330,28,107);SendMessageW(d->users,BM_SETCHECK,d->config.saveUserIds?BST_CHECKED:BST_UNCHECKED,0);
        d->groups=control(L"BUTTON",L"グループIDも保存する",BS_AUTOCHECKBOX|WS_TABSTOP,350,206,330,28,108);SendMessageW(d->groups,BM_SETCHECK,d->config.saveGroupIds?BST_CHECKED:BST_UNCHECKED,0);
        d->highDisplay=control(L"BUTTON",L"高精度モード表示:ON/OFF",BS_AUTOCHECKBOX|WS_TABSTOP,10,236,330,28,109);SendMessageW(d->highDisplay,BM_SETCHECK,person_ocr::GetSettings().showHighPrecision?BST_CHECKED:BST_UNCHECKED,0);
        d->mdbAutomatic=control(L"BUTTON",d->config.mdbAutomatic&&app.mdbEnabled?L"MDB自動記録：ON":L"MDB自動記録：OFF",WS_TABSTOP,350,236,330,28,126);
        EnableWindow(d->mdbAutomatic,app.mdbEnabled&&!Recording());
        control(L"BUTTON",L"適用して閉じる",WS_TABSTOP,430,270,142,28,124);control(L"BUTTON",L"閉じる",WS_TABSTOP,580,270,105,28,IDCANCEL);
        control(L"EDIT",(L"設定保存先："+app.settings.wstring()).c_str(),WS_BORDER|ES_READONLY|ES_AUTOHSCROLL|WS_TABSTOP,10,270,410,28,125);
        d->status=control(L"STATIC",L"停止",0,10,307,675,42,0);d->list=control(L"EDIT",L"",WS_BORDER|WS_VSCROLL|ES_MULTILINE|ES_READONLY,10,357,675,225,0);SetTimer(h,1,500,nullptr);ScaleUiDialog(h);
#ifdef KUNI_ENABLE_TESTS
if(d->fixture)SetTimer(h,2,100,nullptr);
#endif
return TRUE;
    }
    if(!d)return FALSE;
#ifdef KUNI_ENABLE_TESTS
    if(message==WM_TIMER&&wp==2){KillTimer(h,2);d->fixtureOk=SendMessageW(d->highDisplay,BM_GETCHECK,0,0)==BST_UNCHECKED&&SendMessageW(d->users,BM_GETCHECK,0,0)==BST_UNCHECKED&&SendMessageW(d->groups,BM_GETCHECK,0,0)==BST_CHECKED&&!GetDlgItem(h,121)&&!GetDlgItem(h,122)&&IsWindowVisible(GetDlgItem(h,124))&&IsWindowVisible(GetDlgItem(h,IDCANCEL));RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);RECT pathBox{},saveBox{},closeBox{},overlap{};GetWindowRect(GetDlgItem(h,125),&pathBox);GetWindowRect(GetDlgItem(h,124),&saveBox);GetWindowRect(GetDlgItem(h,IDCANCEL),&closeBox);d->fixtureOk=d->fixtureOk&&!IntersectRect(&overlap,&pathBox,&saveBox)&&!IntersectRect(&overlap,&pathBox,&closeBox);d->capture(h);SendMessageW(d->users,BM_SETCHECK,BST_CHECKED,0);SendMessageW(d->groups,BM_SETCHECK,BST_UNCHECKED,0);SendMessageW(d->highDisplay,BM_SETCHECK,BST_CHECKED,0);SendMessageW(h,WM_COMMAND,124,0);auto saved=LoadRecordingConfig();bool legacy=false;auto ocr=JsonObject::Parse(winrt::to_hstring(ReadSettingsSection(RecordingDataRoot(),L"ocr",L"",legacy)));d->fixtureOk=d->fixtureOk&&saved.saveUserIds&&!saved.saveGroupIds&&ocr.GetNamedBoolean(L"showHighPrecision");EndDialog(h,IDOK);return TRUE;}
#endif

    if(message==WM_TIMER){auto [active,statusText,snapshot]=ReadMonitorSnapshot();SetWindowTextW(d->status,statusText.c_str());for(auto c:d->edits)if(c)EnableWindow(c,!active);for(int id:{110,112,115,122,124})EnableWindow(GetDlgItem(h,id),!active);EnableWindow(d->steam,!active);EnableWindow(d->automatic,!active);EnableWindow(d->users,!active);EnableWindow(d->groups,!active);EnableWindow(d->highDisplay,!active);EnableWindow(d->mdbAutomatic,!active&&app.mdbEnabled);try{auto latest=LatestLog(d->config.logFolder);SetWindowTextW(d->edits[1],latest.empty()?L"ログ未検出":latest.c_str());}catch(...){SetWindowTextW(d->edits[1],L"最新ログを一意に選択できません");}std::wstring rows;for(auto& i:snapshot)rows+=i.state+L" | "+i.path+L"\r\n"+i.reason+(i.output.empty()?L"":L"\r\n出力："+i.output)+L"\r\n\r\n";SetWindowTextW(d->list,rows.c_str());return TRUE;}
    if(message==WM_COMMAND){auto id=LOWORD(wp);try{
        if(id==115&&!Recording()){auto path=Choose(h,false);if(!path.empty())SetWindowTextW(d->steam,path.c_str());return TRUE;}
        if((id==110||id==112)&&!Recording()){auto path=Choose(h,id==111);if(!path.empty()){SetWindowTextW(d->edits[id-110],path.c_str());if(id==111)SetWindowTextW(d->edits[0],fs::path(path).parent_path().c_str());}return TRUE;}
        if(id==126&&app.mdbEnabled&&!Recording()){d->config.mdbAutomatic=!d->config.mdbAutomatic;SetWindowTextW(d->mdbAutomatic,d->config.mdbAutomatic?L"MDB自動記録：ON":L"MDB自動記録：OFF");return TRUE;}
        if(id==124){if(Recording())return TRUE;
            d->config.saveUserIds=SendMessageW(d->users,BM_GETCHECK,0,0)==BST_CHECKED;d->config.saveGroupIds=SendMessageW(d->groups,BM_GETCHECK,0,0)==BST_CHECKED;d->config.steamFolder=Text(d->steam);
            d->config.processId=std::stoul(Text(d->edits[4]));d->config.logFolder=Text(d->edits[0]);d->config.photoFolder=Text(d->edits[2]);d->config.autoRecord=true;SetHighPrecisionVisible(SendMessageW(d->highDisplay,BM_GETCHECK,0,0)==BST_CHECKED,SerializeRecordingConfig(d->config),RecordingDataRoot());app.mdb.ConfigureAutomatic(d->config.mdbAutomatic,app.performanceMode);if(app.mdbEnabled)app.mdb.QueueCached(app.allFiles);EndDialog(h,IDOK);
            return TRUE;}
        if(id==IDCANCEL){EndDialog(h,IDCANCEL);return TRUE;}
    }catch(const std::exception& e){MessageBoxW(h,winrt::to_hstring(e.what()).c_str(),L"Stage3 設定・監視エラー",MB_OK|MB_ICONERROR);}catch(...){MessageBoxW(h,L"設定・記録を保全しました。パスと権限を確認してください。",L"Stage3 エラー",MB_OK|MB_ICONERROR);}return TRUE;}
    if(message==WM_CLOSE){EndDialog(h,IDCANCEL);return TRUE;}return FALSE;
}
void OpenDialog(DialogState& state) {
    struct Template {
        DLGTEMPLATE dialog;
        WORD menu, windowClass, title;
    } resource{{WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER,
        0, 0, 0, 0, 350, 270}, 0, 0, 0};
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &resource.dialog, app.window,
        Dialog, reinterpret_cast<LPARAM>(&state));
}
}

void ShowMonitorDialog() {
    PauseAutomaticRecording pause;
    try {
        DialogState state;
        state.config = LoadRecordingConfig();
        OpenDialog(state);
    } catch (...) {
        MessageBoxW(app.window, L"Stage3設定が読めません。元ファイルを保全し、監視は開始しません。",
            L"Stage3", MB_OK | MB_ICONERROR);
    }
}

#ifdef KUNI_ENABLE_TESTS
void CheckRecordingSettingsDialog(const fs::path& folder,const std::function<void(HWND)>& capture) {
    PauseAutomaticRecording pause;
    DialogState state;
    state.fixture = true;
    state.capture = capture;
    state.config.logFolder = state.config.photoFolder = folder.wstring();
    const auto priorHigh = person_ocr::GetSettings().showHighPrecision;
    OpenDialog(state);
    SetHighPrecisionVisible(priorHigh);
    if (!state.fixtureOk) throw std::runtime_error("v0.4.8 ID settings UI defaults/save");
}
#endif
}
