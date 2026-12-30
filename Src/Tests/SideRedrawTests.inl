void RunSideRedrawTests(std::ostream& report){
 auto check=[&](bool ok,const char* label){report<<(ok?"PASS: ":"FAIL: ")<<label<<std::endl;if(!ok)throw std::runtime_error(label);};
 struct Counts{int colors=0,paragraphs=0,text=0,selector=0;} calls;
 auto trace=[](HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data)->LRESULT{auto c=reinterpret_cast<Counts*>(data);if(m==EM_SETCHARFORMAT)++c->colors;if(m==EM_SETPARAFORMAT)++c->paragraphs;if(m==EM_SETTEXTEX)++c->text;if(m==CB_RESETCONTENT)++c->selector;return DefSubclassProc(h,m,w,l);};
 SetWindowSubclass(observationText,trace,6400,reinterpret_cast<DWORD_PTR>(&calls));SetWindowSubclass(app.sideSelector,trace,6400,reinterpret_cast<DWORD_PTR>(&calls));
 struct Unhook{SUBCLASSPROC proc;~Unhook(){RemoveWindowSubclass(observationText,proc,6400);RemoveWindowSubclass(app.sideSelector,proc,6400);}}unhook{trace};
 GuiShellSelect(4);int tab=app.mdbEnabled?4:3;TabCtrl_SetCurSel(app.metadataTabs,tab);app.observationWrap=false;LayoutSideView(true);
 std::wstring log;for(int i=0;i<120;++i)log+=L"12:34:56 join test&usr_12345678-abcd-1234-abcd-123456789abc https://example.com/video/long-path-1234567890\r\n";
 calls={};RenderObservation(log,true);check(calls.text==1&&calls.colors>0,"visible observation renders synthetic log once");
 CHARRANGE tag{9,13};SendMessageW(observationText,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&tag));CHARFORMAT2W color{};color.cbSize=sizeof(color);SendMessageW(observationText,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&color));check(color.crTextColor==ObservationTagColor(L"join"),"tag colors remain correct");
 TabCtrl_SetCurSel(app.metadataTabs,0);LayoutSideView(true);RECT hiddenBefore{};GetWindowRect(observationText,&hiddenBefore);MapWindowPoints(nullptr,app.side,reinterpret_cast<POINT*>(&hiddenBefore),2);calls={};app.sideWidth+=32;Layout();RECT hiddenAfter{};GetWindowRect(observationText,&hiddenAfter);MapWindowPoints(nullptr,app.side,reinterpret_cast<POINT*>(&hiddenAfter),2);
 check(!calls.colors&&!calls.paragraphs&&!calls.text&&EqualRect(&hiddenBefore,&hiddenAfter),"hidden observation skips resize and formatting");
 RenderObservation(log+L"12:34:57 movie https://example.com/new\r\n",true);check(!calls.text&&observationTextDirty,"hidden log update is retained without updating RichEdit");
 app.darkTheme=true;RefreshObservationAppearance();check(!calls.text&&!calls.colors&&observationAppearanceDirty,"hidden theme change defers observation recoloring");
 TabCtrl_SetCurSel(app.metadataTabs,tab);LayoutSideView(true);check(calls.text==1&&Text(observationText).find(L"https://example.com/new")!=std::wstring::npos,"showing observation applies latest pending log once");
 CHARRANGE content{14,18};SendMessageW(observationText,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&content));color={};color.cbSize=sizeof(color);SendMessageW(observationText,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&color));check(color.crTextColor==app.observationColors[1][2],"pending night colors apply when observation becomes visible");app.darkTheme=false;RefreshObservationAppearance();
 RECT simpleBefore{};GetWindowRect(app.simple,&simpleBefore);MapWindowPoints(nullptr,app.side,reinterpret_cast<POINT*>(&simpleBefore),2);calls={};app.sideWidth+=24;Layout();RECT simpleAfter{};GetWindowRect(app.simple,&simpleAfter);MapWindowPoints(nullptr,app.side,reinterpret_cast<POINT*>(&simpleAfter),2);
 check(!calls.colors&&!calls.text&&!calls.paragraphs&&EqualRect(&simpleBefore,&simpleAfter)&&!calls.selector,"OFF wrap resize avoids color, paragraph, hidden simple and selector rebuild");
 app.observationWrap=true;UpdateObservationWrap(true);calls={};SendMessageW(observationText,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&tag));
 POINT middle{(app.splitter.left+app.splitter.right)/2,(app.splitter.top+app.splitter.bottom)/2};SendMessageW(app.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(middle.x,middle.y));
 for(int i=0;i<8;++i)SendMessageW(app.window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(middle.x+i*3,middle.y));
 SendMessageW(app.window,WM_LBUTTONUP,0,MAKELPARAM(middle.x+21,middle.y));CHARRANGE selected{};SendMessageW(observationText,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selected));
 RECT textBounds{};GetClientRect(observationText,&textBounds);check(!calls.colors&&!calls.text&&!app.draggingSplitter&&selected.cpMin==tag.cpMin&&selected.cpMax==tag.cpMax&&textBounds.right>0,"splitter drag finalizes layout without recoloring and preserves selection");
 app.layout=L"bottom";Layout();check(IsWindowVisible(observationText)&&!SidePreviewEnabled(),"bottom observation remains visible without image preview");
 GuiShellSelect(0);calls={};RenderObservation(log,true);check(!calls.text&&!calls.colors,"other category keeps observation UI update deferred");
}
