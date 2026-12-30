void CaptureV0412Ui(const fs::path&,HWND);
namespace {
class EmptyDriveFixture {
    std::wstring device, target;
public:
    explicit EmptyDriveFixture(const fs::path& folder){
        const auto mask=GetLogicalDrives();
        Check(mask!=0);
        wchar_t letter=L'Z';
        while(letter>=L'D'&&(mask&(1u<<(letter-L'A'))))--letter;
        if(letter<L'D')throw std::runtime_error("no available drive letter for export test");
        device={letter,L':'};
        target=L"\\??\\"+folder.wstring();
        Check(DefineDosDeviceW(DDD_RAW_TARGET_PATH|DDD_NO_BROADCAST_SYSTEM,device.c_str(),target.c_str()));
    }
    ~EmptyDriveFixture(){
        DefineDosDeviceW(DDD_RAW_TARGET_PATH|DDD_NO_BROADCAST_SYSTEM|DDD_REMOVE_DEFINITION|DDD_EXACT_MATCH_ON_REMOVE,
            device.c_str(),target.c_str());
    }
    EmptyDriveFixture(const EmptyDriveFixture&)=delete;
    EmptyDriveFixture& operator=(const EmptyDriveFixture&)=delete;
    fs::path Root() const {return device+L"\\";}
};
INT_PTR CALLBACK TestHoldDialog(HWND h,UINT message,WPARAM wp,LPARAM lp){
    if(message==WM_INITDIALOG){
        const auto result=directCopy::ConfirmProc(h,message,wp,lp);
        PostMessageW(h,WM_APP,0,0);
        SetTimer(h,2,4000,nullptr);
        return result;
    }
    if(message==WM_TIMER&&wp==2){EndDialog(h,-2);return TRUE;}
    if(message==WM_APP){
        auto& state=*reinterpret_cast<directCopy::Confirmation*>(GetWindowLongPtrW(h,DWLP_USER));
        auto button=state.button;
        SetFocus(button);
        SendMessageW(button,BM_CLICK,0,0);
        SendMessageW(h,WM_COMMAND,MAKEWPARAM(directCopy::HoldButton,BN_CLICKED),reinterpret_cast<LPARAM>(button));
        SendMessageW(button,WM_KEYDOWN,VK_SPACE,0);
        const bool spaceStarted=state.input==VK_SPACE;
        SendMessageW(button,WM_KEYUP,VK_SPACE,0);
        const bool releaseReset=state.input==0&&state.lit==0;
        SendMessageW(button,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(10,10));
        const bool mouseStarted=state.input==VK_LBUTTON;
        SendMessageW(button,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(-1,10));
        const bool dragReset=state.input==0&&state.lit==0&&GetCapture()!=button;
        SendMessageW(button,WM_KEYDOWN,VK_RETURN,0);
        SetFocus(GetDlgItem(h,IDCANCEL));
        const bool focusReset=state.input==0;
        if(!spaceStarted||!releaseReset||!mouseStarted||!dragReset||!focusReset){EndDialog(h,-3);return TRUE;}
        SetFocus(button);
        PostMessageW(button,WM_KEYDOWN,VK_RETURN,0);
        return TRUE;
    }
    return directCopy::ConfirmProc(h,message,wp,lp);
}
}
int ImageExportTest(){
    auto root=AppDirectory();TestReport report(root/L"export-result.txt");
    auto check=[&](bool ok,const char* text){if(!ok)throw std::runtime_error(text);report<<"PASS: "<<text<<std::endl;};
    try{
        auto base=root/(L"export-tests-"+Unique());fs::create_directories(base/L"a");fs::create_directories(base/L"b");auto repo=TestRepository();
        auto first=base/L"a"/L"写真.png",second=base/L"b"/L"写真.png",third=base/L"a"/L"写真 (2).png",webp=base/L"a"/L"背景.webp";
        for(auto& file:{first,second,third})fs::copy_file(repo/L"Images"/L"KuniVRCPhotEditor_v0.6.6_UI.png",file);fs::copy_file(repo/L"Images"/L"back_img.webp",webp);
        std::vector<std::wstring> files{first.wstring(),second.wstring(),third.wstring(),webp.wstring(),first.wstring()};
        auto entries=Inputs(files);check(entries.size()==4&&entries[0].name==L"写真.png"&&entries[1].name==L"写真 (3).png"&&entries[2].name==L"写真 (2).png","export deduplicates sources and reserves original Unicode/numbered names");entries.clear();
        const BYTE reference[]{'1','2','3','4','5','6','7','8','9'};check((~UpdateZipCrc32(~0u,reference,9))==0xcbf43926u,"ZIP CRC32 matches independent standard vector");check(ClassicZip(65534,0xfffffffeull)&&!ClassicZip(65535,100)&&!ClassicZip(1,0xffffffffull),"ZIP64 boundary is refused before output");
        pendingSavedFiles={first.wstring(),second.wstring()};waitingForSave=true;ImageExportSaved(first.wstring(),third.wstring());check(pendingSavedFiles[0]==third.wstring()&&pendingSavedFiles[1]==second.wstring(),"save-as completion redirects only the matching export source");waitingForSave=false;pendingSavedFiles.clear();
        auto original=MetadataFingerprint(first.wstring());Progress folderProgress;auto folder=base/L"folder";
        auto copied=Export(files,folder,false,folderProgress,[&]{File writer(CreateFileW(first.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));check(writer.get()==INVALID_HANDLE_VALUE,"sources remain locked against writes until publication");});check(copied.success&&folderProgress.files==4&&folderProgress.done==folderProgress.total,"folder export copies and verifies every selected image");
        check(MetadataFingerprint((folder/L"写真.png").wstring())==original&&MetadataFingerprint((folder/L"写真 (3).png").wstring())==MetadataFingerprint(second.wstring())&&MetadataFingerprint((folder/L"背景.webp").wstring())==MetadataFingerprint(webp.wstring()),"folder output preserves exact metadata and image bytes");
        Progress zipProgress;auto archive=base/L"images.zip";auto zipped=Export(files,archive,true,zipProgress);check(zipped.success&&zipProgress.files==4,"stored UTF-8 ZIP contains verified image bytes");
        Progress existing;check(!Export(files,archive,true,existing).success&&fs::file_size(archive)>0,"existing ZIP is never overwritten");
        Progress cancelled;cancelled.afterChunk=[&]{cancelled.cancel=true;};check(!Export(files,base/L"cancelled.zip",true,cancelled).success&&!fs::exists(base/L"cancelled.zip"),"mid-copy ZIP cancellation leaves no final output");
        Progress cancelledFolder;cancelledFolder.afterChunk=[&]{cancelledFolder.cancel=true;};check(!Export(files,base/L"cancelled-folder",false,cancelledFolder).success&&!fs::exists(base/L"cancelled-folder"),"mid-copy folder cancellation removes owned partial files");
        Progress conflict;auto target=base/L"conflict.zip";check(!Export(files,target,true,conflict,[&]{std::ofstream out(target);out<<"keep";}).success&&fs::file_size(target)==4,"destination created during export is preserved");
        Progress missing;check(!Export({(base/L"missing.png").wstring()},base/L"missing.zip",true,missing).success&&!fs::exists(base/L"missing.zip"),"missing image produces no completed archive");
        Progress invalid;check(!Export({(base/L"a").wstring()},base/L"directory.zip",true,invalid).success,"directories are rejected as image sources");
        for(auto& e:fs::directory_iterator(base))check(e.path().filename().wstring().find(L".Kuni-export-")!=0,"partial staging output cleaned");check(MetadataFingerprint(first.wstring())==original,"export never modifies originals");
        auto runCopy=[&](directCopy::Plan plan,directCopy::Choice choice){
            Progress state;
            return directCopy::Run(std::move(plan),choice,state);
        };
        auto directFolder=base/L"direct";fs::create_directory(directFolder);
        using directCopy::Choice;
        auto directPlan=directCopy::Prepare(files,directFolder);
        auto directOutput=runCopy(std::move(directPlan),Choice::Skip);
        if(!directOutput.success)report<<winrt::to_string(directOutput.message)<<std::endl;
        check(directOutput.success&&directOutput.committed==4&&fs::exists(directFolder/L"写真 (3).png")&&
            MetadataFingerprint((directFolder/webp.filename()).wstring())==MetadataFingerprint(webp.wstring()),
            "direct copy preserves bytes and numbers same names without an existing destination");
        auto targetFile=directFolder/first.filename();
        auto seed=[&](const fs::path& path){std::ofstream(path,std::ios::binary|std::ios::trunc)<<"keep";};
        seed(targetFile);
        std::vector<std::wstring> singleCopy{first.wstring()};
        auto emptyFolder=base/L"empty-drive";fs::create_directory(emptyFolder);
        {
            EmptyDriveFixture drive(emptyFolder);
            check(fs::is_empty(drive.Root()),"the test drive root starts empty");
            ComPtr<IShellItem> driveItem;
            winrt::check_hresult(SHCreateItemFromParsingName(drive.Root().c_str(),nullptr,IID_PPV_ARGS(&driveItem)));
            std::wstring selectedPath;
            winrt::check_hresult(FileSystemFolderPath(driveItem.Get(),selectedPath));
            auto unsupportedPath=[](HANDLE,LPWSTR,DWORD,DWORD) -> DWORD {
                SetLastError(ERROR_INVALID_FUNCTION);
                return 0;
            };
            const auto rootCopy=runCopy(directCopy::Prepare(singleCopy,selectedPath,unsupportedPath),Choice::Skip);
            if(!rootCopy.success)report<<winrt::to_string(rootCopy.message)<<std::endl;
            check(rootCopy.success&&rootCopy.destination==drive.Root()&&rootCopy.committed==1&&
                MetadataFingerprint((drive.Root()/first.filename()).wstring())==original,
                "direct copy publishes a verified image in an empty drive root");
            const auto exportedFolderCopy=runCopy(directCopy::Prepare({webp.wstring()},folder,unsupportedPath),Choice::Rename);
            check(exportedFolderCopy.success&&exportedFolderCopy.committed==1&&
                MetadataFingerprint((folder/L"背景 (2).webp").wstring())==MetadataFingerprint(webp.wstring()),
                "an exported folder can receive copies when the final-path query is unsupported");
            auto temp=emptyFolder/L"fallback.part",output=emptyFolder/L"fallback.png";
            fs::copy_file(first,temp);
            File staged(CreateFileW(temp.c_str(),GENERIC_READ|GENERIC_WRITE|DELETE,FILE_SHARE_READ|FILE_SHARE_DELETE,
                nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
            Check(staged.get()!=INVALID_HANDLE_VALUE);
            directCopy::PublishNewByPath(staged.get(),temp,output);
            staged=File();
            check(!fs::exists(temp)&&MetadataFingerprint(output.wstring())==original,
                "pathname fallback publishes the verified staging file without requiring a handle rename");
        }
        auto conflictPlan=directCopy::Prepare(singleCopy,directFolder);
        check(conflictPlan.collisions==1,"direct copy identifies an existing same-name destination");
        auto aborted=runCopy(std::move(conflictPlan),Choice::Cancel);
        auto skippedCopy=runCopy(directCopy::Prepare(singleCopy,directFolder),Choice::Skip);
        auto renamedCopy=runCopy(directCopy::Prepare(singleCopy,directFolder),Choice::Rename);
        check(aborted.committed==0&&skippedCopy.success&&skippedCopy.committed==0&&renamedCopy.success&&
            renamedCopy.committed==1&&fs::file_size(targetFile)==4&&fs::exists(directFolder/L"写真 (4).png"),
            "cancel and skip preserve the existing file, and rename finds a free number");
        auto replacedCopy=runCopy(directCopy::Prepare(singleCopy,directFolder),Choice::Replace);
        if(!replacedCopy.success)report<<winrt::to_string(replacedCopy.message)<<std::endl;
        check(replacedCopy.success&&replacedCopy.committed==1&&MetadataFingerprint(targetFile.wstring())==original,
            "replacement publishes only after verified copying");
        auto sameSource=runCopy(directCopy::Prepare(singleCopy,first.parent_path()),Choice::Replace);
        check(sameSource.success&&sameSource.committed==0&&MetadataFingerprint(first.wstring())==original,
            "same source and destination is protected");
        auto changed=directCopy::Prepare(singleCopy,directFolder);
        seed(targetFile);
        auto stale=runCopy(std::move(changed),Choice::Replace);
        check(!stale.success&&stale.committed==0&&fs::file_size(targetFile)==4,"overwrite preserves a changed destination");
        auto partialFolder=base/L"direct-partial";fs::create_directory(partialFolder);
        auto partial=directCopy::Prepare({first.wstring(),webp.wstring()},partialFolder);
        seed(partialFolder/webp.filename());
        auto partialResult=runCopy(std::move(partial),Choice::Skip);
        check(!partialResult.success&&partialResult.committed==1&&fs::file_size(partialFolder/webp.filename())==4&&
            std::distance(fs::directory_iterator(partialFolder),fs::directory_iterator{})==2,
            "late conflicting file is preserved, prior output is kept, and staging is cleaned");
        directCopy::Confirmation hold{1};
        struct HoldTemplate {DLGTEMPLATE dialog;WORD menu,cls,title;};
        alignas(DWORD) HoldTemplate holdUi{{WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER,0,0,0,0,325,115},0,0,0};
        auto holdResult=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&holdUi.dialog,app.window,TestHoldDialog,reinterpret_cast<LPARAM>(&hold));
        check(holdResult==INT_PTR(Choice::Replace)&&GetTickCount64()-hold.started>=directCopy::HoldDuration,
            "hold ignores click activation, resets on release, drag and focus loss, and accepts a one-second Enter hold");
        OpenProgress(true);
        busy=true;
        SendMessageW(progressWindow,WM_COMMAND,IDCANCEL,0);
        check(!IsWindowVisible(GetDlgItem(progressWindow,IDCANCEL))&&!progress.cancel&&!CloseImageExport()&&
            exitRequested&&!progress.cancel,"direct copy has no cancel and queues application close");
        exitRequested=false;
        worker=std::async(std::launch::async,[directOutput]{return directOutput;});
        if(worker.wait_for(std::chrono::seconds(4))!=std::future_status::ready)throw std::runtime_error("direct copy completion timeout");
        PollImageExport();
        std::ifstream savedSettings(app.settings,std::ios::binary);
        const std::string savedBytes((std::istreambuf_iterator<char>(savedSettings)),{});
        check(!busy&&completed==directFolder&&ParseViewerSettings(savedBytes).lastDirectCopyFolder==directFolder.wstring(),
            "a completed direct copy remembers the destination in settings");
        savedSettings.close();
        SendMessageW(progressWindow,WM_CLOSE,0,0);
        auto pump=[](){MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}};
        OpenFolder((base/L"a").wstring());auto until=GetTickCount64()+10000;while(app.folderPending){pump();if(GetTickCount64()>until)throw std::runtime_error("export list fixture timeout");Sleep(10);}
        std::vector<int> indices;for(int i=0;i<int(app.files.size());++i)if(!IsFolderItem(i))indices.push_back(i);check(indices.size()>=2,"image list fixture ready");
        app.updatingSelection=true;ListView_SetItemState(app.list,-1,0,LVIS_SELECTED|LVIS_FOCUSED);for(size_t i=0;i<2;++i)ListView_SetItemState(app.list,indices[i],LVIS_SELECTED,LVIS_SELECTED);app.updatingSelection=false;app.selectionCountsDirty=true;auto selected=SelectedFiles().size();
        mylist::Id registrationTarget=0;{mylist::Store store(root,mylist::LoadConfig(root));registrationTarget=store.Create(L"右クリック & 登録試験");}
        menuFixture=[&](HMENU menu){auto sub=GetSubMenu(menu,0);check(sub&&GetMenuItemCount(sub)==3&&!(GetMenuState(sub,1,MF_BYCOMMAND)&MF_GRAYED)&&!(GetMenuState(sub,CopyCommand,MF_BYCOMMAND)&MF_GRAYED),"right-click menu offers ZIP, folder, and direct copy for selected images");check(SelectedFiles().size()==selected,"right-click preserves multi-selection");return 0;};
        ListView_EnsureVisible(app.list,indices[0],FALSE);RECT item{};ListView_GetItemRect(app.list,indices[0],&item,LVIR_ICON);auto point=MAKELPARAM(item.left+4,item.top+4);SendMessageW(app.list,WM_RBUTTONDOWN,MK_RBUTTON,point);SendMessageW(app.list,WM_RBUTTONUP,0,point);SendMessageW(app.list,WM_CONTEXTMENU,reinterpret_cast<WPARAM>(app.list),LPARAM(-1));menuFixture={};
        menuFixture=[&](HMENU menu){auto lists=mylist::RegistrationLists();auto sub=GetSubMenu(menu,1);check(sub&&GetMenuItemCount(sub)==int(lists.size()),"context registration submenu lists every saved list");check(!(GetMenuState(menu,51,MF_BYCOMMAND)&MF_GRAYED),"new-list action enabled with selected images");auto at=std::find_if(lists.begin(),lists.end(),[&](const mylist::List& row){return row.id==registrationTarget;});check(at!=lists.end(),"context command maps stable list ID");auto index=int(at-lists.begin());wchar_t label[256]{};GetMenuStringW(sub,index,label,256,MF_BYPOSITION);check(std::wstring(label)==L"右クリック && 登録試験","list names escape menu accelerators");return 1000+index;};ShowImageContextMenu({0,0});menuFixture={};
        {mylist::Store store(root,mylist::LoadConfig(root));check(store.Items(registrationTarget).size()==selected,"context command registers all selected images directly into chosen list");store.RemoveList(registrationTarget);}
        selected=1;menuFixture=[&](HMENU){check(SelectedFiles().size()==1,"right-click unselected image replaces selection");return 0;};ListView_EnsureVisible(app.list,indices.back(),FALSE);ListView_GetItemRect(app.list,indices.back(),&item,LVIR_ICON);point=MAKELPARAM(item.left+4,item.top+4);PostMessageW(app.list,WM_RBUTTONUP,0,point);SendMessageW(app.list,WM_RBUTTONDOWN,MK_RBUTTON,point);SendMessageW(app.list,WM_RBUTTONUP,0,point);menuFixture={};
        app.updatingSelection=true;ListView_SetItemState(app.list,-1,0,LVIS_SELECTED);app.updatingSelection=false;app.selectionCountsDirty=true;menuFixture=[&](HMENU menu){check(GetMenuState(GetSubMenu(menu,0),1,MF_BYCOMMAND)&MF_GRAYED,"export disabled without selected images");check((GetMenuState(menu,51,MF_BYCOMMAND)&MF_GRAYED)&&(GetMenuState(menu,1,MF_BYPOSITION)&MF_GRAYED),"new-list and registration submenu disabled without selected images");return 0;};ShowImageContextMenu({0,0});menuFixture={};
        if(menuFixtureError)std::rethrow_exception(menuFixtureError);

        menuFixture=[&](HMENU menu){check((GetMenuState(menu,SetBackground,MF_BYCOMMAND)&MF_GRAYED)&&(GetMenuState(menu,OpenExplorer,MF_BYCOMMAND)&MF_GRAYED),"single-image actions disabled without selection");return 0;};ShowImageContextMenu({0,0});
        ListView_SetItemState(app.list,indices[0],LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);FlushSelectionUpdate();auto single=SelectedFiles();check(single.size()==1,"single image selected for context actions");
        bool opened=false;explorerFixture=[&](PCIDLIST_ABSOLUTE parent,UINT count,PCUITEMID_CHILD_ARRAY children){wchar_t parentPath[32768]{};check(SHGetPathFromIDListEx(parent,parentPath,32768,0)&&Same(parentPath,fs::path(single[0]).parent_path().wstring()),"Explorer receives the actual source folder PIDL");check(count==1&&children&&children[0],"Explorer receives exactly one selected file");opened=true;return S_OK;};
        menuFixture=[&](HMENU menu){check(!(GetMenuState(menu,OpenExplorer,MF_BYCOMMAND)&MF_GRAYED)&&!(GetMenuState(menu,SetBackground,MF_BYCOMMAND)&MF_GRAYED),"both image context actions enabled for one image");return int(OpenExplorer);};ShowImageContextMenu({0,0});check(opened,"Explorer menu action dispatches through Shell API");explorerFixture={};
        auto fingerprint=MetadataFingerprint(single[0]);menuFixture=[&](HMENU){return int(SetBackground);};ShowImageContextMenu({0,0});until=GetTickCount64()+15000;while(app.backgroundLoading){pump();if(GetTickCount64()>until)throw std::runtime_error("context background timeout");Sleep(10);}check(HasBackdrop()&&app.backgroundPath!=single[0]&&MetadataFingerprint(app.backgroundPath)==fingerprint,"background action applies an exact managed copy");check(MetadataFingerprint(single[0])==fingerprint,"background action preserves original image");
        auto managed=app.backgroundPath;RunImageAction(SetBackground,{managed});until=GetTickCount64()+10000;while(app.backgroundLoading){pump();if(GetTickCount64()>until)throw std::runtime_error("managed background timeout");Sleep(10);}check(app.backgroundPath==managed,"managed background is reused without another copy");
        ListView_SetItemState(app.list,indices[1],LVIS_SELECTED,LVIS_SELECTED);FlushSelectionUpdate();menuFixture=[&](HMENU menu){check((GetMenuState(menu,SetBackground,MF_BYCOMMAND)&MF_GRAYED)&&(GetMenuState(menu,OpenExplorer,MF_BYCOMMAND)&MF_GRAYED),"single-image actions disabled for multiple images");return 0;};ShowImageContextMenu({0,0});menuFixture={};if(menuFixtureError)std::rethrow_exception(menuFixtureError);ClearBackdrop();
        OpenProgress();progress.done=5*1024*1024;progress.total=10*1024*1024;progress.count=4;progress.files=2;busy=true;UpdateEditorControls();worker=std::async(std::launch::async,[]{Sleep(500);return ExportResult{true,L"テスト出力完了",fs::path(L"C:\\test\\images.zip")};});PollImageExport();CaptureV0412Ui(root/L"export-progress.png",progressWindow);check(ImageExportBusy()&&!IsWindowEnabled(app.saveButton),"background export disables image save");
        until=GetTickCount64()+5000;while(busy){PollImageExport();pump();if(GetTickCount64()>until)throw std::runtime_error("export completion timeout");Sleep(10);}check(IsWindowEnabled(GetDlgItem(progressWindow,102)),"completion offers output-folder action");DestroyWindow(progressWindow);progressWindow=nullptr;completed.clear();
        report<<"ARTIFACT: "<<winrt::to_string(base.wstring())<<std::endl;report<<"ALL PASSED"<<std::endl;return 0;
    }catch(const winrt::hresult_error& e){report<<"FAIL HRESULT: "<<unsigned(e.code())<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;}
    explorerFixture={};menuFixture={};if(worker.valid()){progress.cancel=true;worker.wait();}busy=false;if(progressWindow){DestroyWindow(progressWindow);progressWindow=nullptr;}return 1;
}

int SevenZipExportTest(){
    auto root=AppDirectory();TestReport report(root/L"sevenzip-result.txt");auto check=[&](bool ok,const char* text){if(!ok)throw std::runtime_error(text);report<<"PASS: "<<text<<std::endl;};
    try{
        const fs::path sevenZip=L"E:\\UserApplications\\7-Zip\\7z.exe";
        if(!fs::is_regular_file(sevenZip)){report<<"SKIP: configured test installation of 7-Zip is unavailable\n";return TestSkipped;}
        RunSevenZipSettingsTests(root,report);
        auto base=root/(L"7zip 出力-"+Unique());fs::create_directories(base/L"a");fs::create_directories(base/L"b");auto repo=TestRepository();auto first=base/L"a"/L"写真.png",second=base/L"b"/L"写真.png",third=base/L"a"/L"背景.webp";fs::copy_file(repo/L"Images"/L"KuniVRCPhotEditor_v0.6.6_UI.png",first);fs::copy_file(first,second);fs::copy_file(repo/L"Images"/L"back_img.webp",third);std::vector<std::wstring> images{first.wstring(),second.wstring(),third.wstring()};auto original=MetadataFingerprint(first.wstring());
        SevenZipOptions options;options.enabled=true;options.executable=L"E:\\UserApplications\\7-Zip\\7z.exe";const std::wstring secret=L" 検証 Pass &^%\"末尾 ";
        for(bool seven:{false,true})for(int level:{0,1,3,5,7,9}){options.seven=seven;options.level=level;Progress p;auto path=base/(std::wstring(seven?L"level-7z-":L"level-zip-")+std::to_wstring(level)+(seven?L".7z":L".zip"));auto result=Export(images,path,true,p,{},&options);if(!result.success)report<<"INFO: "<<winrt::to_string(result.message)<<std::endl;check(result.success&&p.files==3&&p.done==p.total,"actual 7zip format/level archive and extracted bytes verified");}
        options.level=5;options.encrypted=true;
        for(bool seven:{false,true}){options.seven=seven;options.encryptNames=seven;auto pass=seven?secret:std::wstring(L" Pass &^%\"end ");Progress p;auto path=base/(seven?L"encrypted.7z":L"encrypted.zip");auto result=Export(images,path,true,p,{},&options,pass);if(!result.success)report<<"INFO: "<<winrt::to_string(result.message)<<std::endl;check(result.success&&p.files==3,"AES archive verified with supported symbols/spaces or Unicode password via stdin");std::atomic<bool> cancel{false};auto wrong=RunSevenZip(options,{L"t",L"-sccUTF-8",path.wstring()},base,L"wrong-password",cancel);check(wrong.code!=0,"wrong password fails archive verification");check(wrong.output.find(winrt::to_string(secret))==std::string::npos,"password not echoed into process result");}
        Progress emptyPassword;check(!Export(images,base/L"no-password.7z",true,emptyPassword,{},&options).success&&!fs::exists(base/L"no-password.7z"),"missing session password cannot produce plaintext archive");
        SevenZipOptions missing=options;missing.executable=(base/L"missing"/L"7z.exe").wstring();Progress failure;check(!Export(images,base/L"missing.7z",true,failure,{},&missing,secret).success&&!fs::exists(base/L"missing.7z"),"missing 7zip fails without unencrypted fallback");
        Progress cancelled;cancelled.afterChunk=[&]{cancelled.cancel=true;};check(!Export(images,base/L"cancelled.7z",true,cancelled,{},&options,secret).success&&!fs::exists(base/L"cancelled.7z"),"external export preparation cancellation cleans owned files");
        for(auto& file:fs::directory_iterator(base))check(file.path().filename().wstring().find(L".Kuni-export-")!=0,"7zip staging directories fully cleaned");check(MetadataFingerprint(first.wstring())==original,"7zip export preserves source bytes");report<<"ARTIFACT: "<<winrt::to_string(base.wstring())<<std::endl;report<<"ALL PASSED"<<std::endl;return 0;
    }catch(const winrt::hresult_error& e){report<<"FAIL HRESULT: "<<unsigned(e.code())<<std::endl;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<std::endl;}return 1;
}
