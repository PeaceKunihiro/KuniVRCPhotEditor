#include "ViewerRuntime.h"
#include "Performance.h"
#include <psapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#pragma comment(lib,"psapi.lib")
#pragma comment(lib,"pdh.lib")
void CaptureV0412Ui(const fs::path&,HWND);
namespace perf {
#ifdef KUNI_ENABLE_TESTS
std::vector<fs::path> MakeBenchmarkFiles(const fs::path& folder,unsigned count);
namespace {std::atomic<bool> profiling=false;std::atomic<uint64_t> posted=0;std::vector<uint64_t> latencies;}
void Probe(){auto began=posted.exchange(0);if(profiling&&began)latencies.push_back(GetTickCount64()-began);}
#endif
void EnsureWorkers(){
 auto count=Snapshot().limit;while(app.thumbnailWorkers.size()<count){auto index=unsigned(app.thumbnailWorkers.size());++app.activeWorkers;try{app.thumbnailWorkers.emplace_back(Worker,true,index);}catch(...){--app.activeWorkers;Counts(L"追加ワーカーを作成できませんでした。既存ワーカーで継続します。");break;}}
 app.wake.notify_all();
}
namespace {
enum {CpuLabel=7300,Standard,High,Maximum,Notice,Live};
struct Dialog {int mode=0;std::function<void(HWND)> inspect;};
std::wstring ModeText(int mode){auto c=Hardware();return std::wstring(mode==0?L"標準（初期値）":mode==1?L"高":L"最高")+L"：最大 "+std::to_wstring(Limit(mode,c))+L" 並列";}
void StatusText(HWND h){auto s=Snapshot();auto text=L"上限 "+std::to_wstring(s.limit)+L" ／ 実行 "+std::to_wstring(s.active)+L" ／ 待機 "+std::to_wstring(s.waiting)+L"（RAM待ち "+std::to_wstring(s.memoryWaiting)+L"）";if(Text(GetDlgItem(h,Live))!=text)SetDlgItemTextW(h,Live,text.c_str());}
void NoticeText(HWND h,Dialog& d){SetDlgItemTextW(h,Notice,d.mode==2?L"最高ではCPU・ストレージ負荷が増え、他のアプリの動作に影響する可能性があります。":L"RAM残量に応じて実際の並列数を抑えます。上限を下げた場合、実行中の処理は完了後に減ります。");}
void Layout(HWND h){RECT r{};GetClientRect(h,&r);int row=UiControlHeight()+4,bottom=r.bottom-row-12,width=std::max(1L,r.right-24);MoveWindow(GetDlgItem(h,CpuLabel),12,10,width,row,TRUE);for(int i=0;i<3;++i)MoveWindow(GetDlgItem(h,Standard+i),12,12+(i+1)*row,width,row,TRUE);MoveWindow(GetDlgItem(h,Notice),12,16+4*row,width,std::max(1,bottom-(20+5*row)),TRUE);MoveWindow(GetDlgItem(h,Live),12,bottom-row-4,width,row,TRUE);MoveWindow(GetDlgItem(h,IDOK),r.right-220,bottom,98,row-4,TRUE);MoveWindow(GetDlgItem(h,IDCANCEL),r.right-112,bottom,100,row-4,TRUE);}
INT_PTR CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l){auto d=reinterpret_cast<Dialog*>(GetWindowLongPtrW(h,DWLP_USER));if(m==WM_INITDIALOG){d=reinterpret_cast<Dialog*>(l);SetWindowLongPtrW(h,DWLP_USER,l);SetWindowTextW(h,L"パフォーマンス");auto add=[&](const wchar_t* cls,const wchar_t* text,int id,DWORD style=0){auto c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(UiFont()),TRUE);};auto c=Hardware();auto title=L"物理コア："+std::to_wstring(c.physical)+L" ／ 論理プロセッサ："+std::to_wstring(c.logical);add(L"STATIC",title.c_str(),CpuLabel);for(int i=0;i<3;++i)add(L"BUTTON",ModeText(i).c_str(),Standard+i,BS_AUTORADIOBUTTON|WS_TABSTOP|(i?0:WS_GROUP));CheckRadioButton(h,Standard,Maximum,Standard+d->mode);add(L"STATIC",L"",Notice);add(L"STATIC",L"",Live);add(L"BUTTON",L"適用",IDOK,BS_DEFPUSHBUTTON|WS_TABSTOP);add(L"BUTTON",L"キャンセル",IDCANCEL,WS_TABSTOP);SetWindowPos(h,nullptr,0,0,640,std::max(360,7*(UiControlHeight()+4)+70),SWP_NOMOVE|SWP_NOZORDER);ApplyDialogTheme(h);NoticeText(h,*d);StatusText(h);Layout(h);SetTimer(h,1,500,nullptr);if(d->inspect)d->inspect(h);return TRUE;}
 if(!d)return FALSE;if(m==WM_SIZE){Layout(h);return TRUE;}if(m==WM_GETMINMAXINFO){reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={480,std::max(320,7*(UiControlHeight()+4)+70)};return TRUE;}if(m==WM_TIMER){StatusText(h);return TRUE;}if(m==WM_CLOSE||(m==WM_COMMAND&&LOWORD(w)==IDCANCEL)){EndDialog(h,IDCANCEL);return TRUE;}
 if(m==WM_COMMAND){int id=LOWORD(w);if(id>=Standard&&id<=Maximum){d->mode=id-Standard;CheckRadioButton(h,Standard,Maximum,id);NoticeText(h,*d);return TRUE;}if(id==IDOK){int old=app.performanceMode;app.performanceMode=d->mode;if(!SaveSettings()){app.performanceMode=old;return TRUE;}Configure(d->mode);app.mdb.ConfigureAutomatic(stage3::MdbAutomaticEnabled(),d->mode);if(app.mdbEnabled)app.mdb.QueueCached(app.allFiles);EnsureWorkers();EndDialog(h,IDOK);return TRUE;}}
 if(m==WM_NOTIFY&&reinterpret_cast<NMHDR*>(l)->code==NM_CUSTOMDRAW){SetWindowLongPtrW(h,DWLP_MSGRESULT,ThemeNotify(reinterpret_cast<NMHDR*>(l)));return TRUE;}
 if(m==WM_DRAWITEM&&ThemeDrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(l)))return TRUE;if(m==WM_CTLCOLORSTATIC||m==WM_CTLCOLOREDIT||m==WM_CTLCOLORBTN)return ThemeControlColor(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));if(m==WM_ERASEBKGND){RECT r{};GetClientRect(h,&r);FillRect(reinterpret_cast<HDC>(w),&r,ThemeBrush());return TRUE;}return FALSE;
}
}
void ShowDialog(HWND h,const std::function<void(HWND)>& inspect){Dialog d{app.performanceMode,inspect};struct Template{DLGTEMPLATE d;WORD menu,cls,title;}t{{WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_CLIPCHILDREN|DS_MODALFRAME|DS_CENTER,0,0,0,0,400,260},0,0,0};DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&t.d,h,Proc,reinterpret_cast<LPARAM>(&d));}
#ifdef KUNI_ENABLE_TESTS
#include "Tests/PerformanceUiTests.inl"
#endif
}
