void TitleUiTest(std::ostream& report){
 auto check=[&](bool ok,const char* label){report<<(ok?"PASS: ":"FAIL: ")<<label<<std::endl;Need(ok,label);};
 const std::wstring base=L"KuniVRCPhotEditor v" KUNI_VERSION_TEXT;
 const std::wstring prefix=base+L" — マイリスト：",longName(200,L'長');
 Id first=0,second=0;{Store store(AppDirectory(),LoadConfig(AppDirectory()));first=store.Create(L"タイトル確認 "+Unique());second=store.Create(longName);}
 viewedList=0;viewedName.clear();GuiShellSelect(2);check(Text(app.window)==base,"no selected list uses standard window title");
 ViewList(first);check(Text(app.window).find(prefix)==0,"OFF selected list name is added to main window title");
 ViewList(second);check(Text(app.window)==prefix+longName,"long list name is passed in full to native title bar");
 GuiShellSelect(3);check(Text(app.window)==base,"other categories restore standard title");
 GuiShellSelect(2);check(Text(app.window)==prefix+longName,"returning to MyList restores selected list title");
 Show(app.window,{},[&](HWND h){
  auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));check(Editing()&&Text(app.window)==prefix+longName,"ON selected list uses the same title");
  SetDlgItemTextW(h,Name,L"変更後のリスト名");SendMessageW(h,WM_COMMAND,RenameList,0);check(Text(app.window)==prefix+L"変更後のリスト名","rename immediately updates main window title");
  BeginDraft(*s,{});check(Text(app.window)==base,"uncreated draft has no selected-list title");ToggleEditing();check(Text(app.window)==prefix+L"変更後のリスト名","OFF restores saved list name after draft cancellation");
  s->store->RemoveList(second);Refresh(*s);check(Text(app.window).find(L"変更後のリスト名")==std::wstring::npos,"deleting selected list removes its old name from title");
  EndEditing();
 },false,true);
 GuiShellSelect(0);check(Text(app.window)==base,"File category restores standard title");
 {Store store(AppDirectory(),LoadConfig(AppDirectory()));store.RemoveList(first);}
}
void CategoryUiTest(const fs::path& photo,std::ostream& report){
 auto check=[&](bool ok,const char* label){report<<(ok?"PASS: ":"FAIL: ")<<label<<std::endl;Need(ok,label);};
 GuiShellSelect(2);for(int id:{7023,7024,7025,7026})check(IsWindowVisible(GetDlgItem(app.shellPane,id))&&IsWindowEnabled(GetDlgItem(app.shellPane,id)),"OFF category exposes common action entry");
 Id id=0;{Store store(AppDirectory(),LoadConfig(AppDirectory()));id=store.Create(L"カテゴリ試験 "+Unique());Progress p;store.Add(id,{photo.wstring()},p);}
 auto folder=app.folder;auto files=app.files;auto selected=SelectedFiles();
 ViewList(id);check(app.mylistView&&app.files.size()==1,"saved-list browsing uses normal image list");GuiShellSelect(0);
 check(!app.mylistView&&app.folder==folder&&app.files==files&&SelectedFiles()==selected,"File category restores directory and image selection");
 GuiShellSelect(2);
 Show(app.window,{},[&](HWND h){
  auto s=reinterpret_cast<UiState*>(GetWindowLongPtrW(h,DWLP_USER));
  check(Editing()&&IsWindowVisible(GetDlgItem(h,RenameList)),"ON category exposes explicit rename action");
  SetDlgItemTextW(h,Name,L"名前変更確認");SendMessageW(h,WM_COMMAND,RenameList,0);
  auto lists=s->store->Lists();check(std::any_of(lists.begin(),lists.end(),[&](auto& row){return row.id==id&&row.name==L"名前変更確認";}),"rename action updates selected saved list");
  auto pixel=[&](){auto dc=CreateCompatibleDC(nullptr);auto screen=GetDC(nullptr);auto image=CreateCompatibleBitmap(screen,180,40);ReleaseDC(nullptr,screen);auto old=SelectObject(dc,image);DRAWITEMSTRUCT d{};d.CtlID=7020;d.CtlType=ODT_BUTTON;d.hwndItem=GetDlgItem(app.shellPane,7020);d.hDC=dc;d.rcItem={0,0,180,40};SendMessageW(app.shellPane,WM_DRAWITEM,7020,reinterpret_cast<LPARAM>(&d));auto color=GetPixel(dc,2,2);SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);return color;};
  for(bool night:{false,true}){app.darkTheme=night;ApplyTheme();::Layout();auto a=pixel();SendMessageW(app.shellPane,WM_TIMER,19,0);auto b=pixel();check((a==RGB(255,0,0)&&b==ThemeBackground())||(b==RGB(255,0,0)&&a==ThemeBackground()),"ON button alternates red and main UI theme background");}
  ToggleEditing();check(!Editing()&&IsWindowVisible(app.list)&&app.mylistView,"OFF keeps normal thumbnails visible");
  for(int control:{ImageActions,PlayActions,ZipActions,Settings})check(IsWindowVisible(GetDlgItem(h,control))&&IsWindowEnabled(GetDlgItem(h,control)),"OFF manager retains common action button");
  ListView_SetItemState(app.list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);check(Selection(*s).size()==1&&Selection(*s)[0].list==id,"OFF image actions use selection from normal list");
  SendMessageW(h,WM_COMMAND,Play,0);check(s->player.playing&&s->player.separate&&IsWindowVisible(s->player.separate),"OFF playback command opens existing image display window");
  ToggleEditing();GuiShellSelect(3);check(pixel()==ThemeBackground(),"leaving category suspends editing highlight");GuiShellSelect(2);
  app.shellCollapsed=true;::Layout();check(pixel()==ThemeBackground(),"collapsed category suspends editing highlight");app.shellCollapsed=false;::Layout();
  ToggleEditing();auto count=s->store->Lists().size();Show(app.window,{}, {},true);check(s->createSelected&&Editing(),"new-list entry reuses the active controller as an editable draft");ToggleEditing();check(!Editing()&&!s->createSelected&&s->store->Lists().size()==count,"leaving a draft restores OFF controls without creating an empty list");
  GuiShellSelect(0);check(!Active()&&!app.mylistView&&app.files==files,"File category closes management and restores directory");
 },false,true);
 {Store store(AppDirectory(),LoadConfig(AppDirectory()));store.RemoveList(id);}
}
void RegistrationUiTest(const fs::path& photo,std::ostream& report){
 auto check=[&](bool ok,const char* label){report<<(ok?"PASS: ":"FAIL: ")<<label<<std::endl;Need(ok,label);};
 auto store=std::make_shared<Store>(AppDirectory(),LoadConfig(AppDirectory()));activeStore=store;
 struct Reset{~Reset(){activeStore.reset();}}reset;
 auto config=store->Configuration();config.automatic=false;store->Configure(config);
 auto list=store->Create(L"登録進捗試験 "+Unique());
 for(bool dark:{false,true}){
  app.darkTheme=dark;ApplyTheme();
  RegisterSelected(app.window,list,{photo.wstring(),photo.wstring(),(photo.parent_path()/L"invalid.txt").wstring()},[&](HWND h){
   auto s=reinterpret_cast<Registration*>(GetWindowLongPtrW(h,DWLP_USER));
   check(GetDlgItem(h,RegistrationBar)&&GetDlgItem(h,RegistrationFile)&&IsWindowEnabled(GetDlgItem(h,IDCANCEL)),"registration dialog exposes progress, filename and cancellation in current theme");
   check(s->worker.wait_for(std::chrono::seconds(10))==std::future_status::ready,"synthetic registration completes within smoke-test deadline");
   UpdateRegistration(h,*s);auto v=s->status.Read();
   check(v.done==3&&v.total==3&&v.failed==1&&v.added==(dark?0:1)&&v.duplicates==(dark?2:1)&&SendDlgItemMessageW(h,RegistrationBar,PBM_GETPOS,0,0)==100,"registered, duplicate and failed files all advance progress to 100 percent");
  });
 }
 config.automatic=true;store->Configure(config);
 RegisterSelected(app.window,list,{photo.wstring()},[&](HWND h){
  auto s=reinterpret_cast<Registration*>(GetWindowLongPtrW(h,DWLP_USER));
  check(s->worker.wait_for(std::chrono::seconds(10))==std::future_status::ready,"automatic cache phase completes within smoke-test deadline");
  UpdateRegistration(h,*s);auto v=s->status.Read();check(v.caching&&v.done==1&&v.cacheDone==v.cacheTotal&&v.cacheTotal==1,"automatic cache progress is separate from registration file counts");
 });
 Progress cancelled;cancelled.Cancel();RegistrationStatus status;bool stopped=false;
 try{RegisterImages(store,list,{photo.wstring()},cancelled,status);}catch(...){stopped=true;}
 check(stopped&&status.Read().done==0&&store->Items(list).size()==1,"cancellation preserves registered entries and does not mark unprocessed files complete");
 store->RemoveList(list);
}
