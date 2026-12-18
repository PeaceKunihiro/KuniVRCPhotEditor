void RunJournalTests(const fs::path& directory,std::ostream& report){
    auto previousRoot=testDataRoot;
    struct RootGuard {fs::path root;~RootGuard(){testDataRoot=std::move(root);}} guard{previousRoot};
    auto check=[&](bool result,const char* label){
        if(!result)throw std::runtime_error(label);
        report<<"PASS: "<<label<<std::endl;
    };
    auto fixture=[&](const wchar_t* name){
        testDataRoot=directory/name;
        fs::create_directories(testDataRoot);
        return Data(L"stage3-journal.json");
    };
    auto item=[](std::wstring path,const wchar_t* state,Time detected,std::wstring detail={}){
        Pending result;result.item.path=std::move(path);result.item.state=state;
        result.item.reason=std::move(detail);result.detected=detected;result.retryAt=detected;
        return result;
    };
    auto insert=[](PendingPhotos& rows,Pending row){auto path=row.item.path;rows.emplace(path,std::move(row));};
    auto read=[](const fs::path& path){std::ifstream file(path,std::ios::binary);return std::string(std::istreambuf_iterator<char>(file),{});};
    auto rejects=[](auto run){
        try{run();}catch(const JournalFailure&){return true;}
        return false;
    };

    auto active=fixture(L"count");
    PendingPhotos rows;
    for(size_t i=0;i<JournalItemLimit;++i)
        insert(rows,item(L"row-"+std::to_wstring(i),L"完了",Time(i)));
    insert(rows,item(L"hold",L"保留",-10));
    insert(rows,item(L"retry",L"失敗",-20));
    Journal(rows);
    auto restored=Restore();
    check(restored.size()==JournalItemLimit&&restored.count(L"hold")&&restored.count(L"retry")&&
        !restored.count(L"row-0")&&!restored.count(L"row-1")&&restored.count(L"row-2"),
        "count limit archives only oldest completed rows and retains holds and retries on reopen");
    {
        JournalArchive archive(active);
        check(archive.Contains(L"ROW-0")&&archive.Contains(L"row-1")&&!archive.Contains(L"hold"),
            "archived paths remain available for duplicate prevention");
        auto original=item(L"row-0",L"完了",0);
        archive.Add(original.item.path,EncodeJournalRow(original));
        archive.Commit();
        JournalArchive::Statement count(archive,"SELECT COUNT(*) FROM completed");
        check(count.Step()==SQLITE_ROW&&sqlite3_column_int(count.query,0)==2,"repeating archive commit does not duplicate history");
    }

    active=fixture(L"bytes");
    rows.clear();
    std::wstring japanese(1500000,L'記');
    insert(rows,item(L"alpha",L"完了",1,japanese));
    insert(rows,item(L"beta",L"完了",1,japanese));
    insert(rows,item(L"waiting",L"待機",-100));
    Journal(rows);
    restored=Restore();
    check(fs::file_size(active)<=JournalByteLimit&&restored.count(L"beta")&&restored.count(L"waiting")&&
        !restored.count(L"alpha"),"UTF-8 byte limit and stable tie ordered by path");

    fixture(L"legacy");
    active=testDataRoot/L"stage3-journal.json";
    {
        std::ofstream file(active,std::ios::binary);
        file<<"{\n\"items\":[";
        for(size_t i=0;i<=JournalItemLimit;++i){
            if(i)file<<',';
            file<<EncodeJournalRow(item(L"legacy-"+std::to_wstring(i),L"完了",Time(i),std::wstring(110,L'旧')));
        }
        file<<"],\"version\":1.0}";
    }
    check(fs::file_size(active)>JournalByteLimit,"legacy fixture exceeds the previous byte and item limits");
    restored=Restore();
    check(fs::file_size(active)<=JournalByteLimit&&restored.size()<=JournalItemLimit&&
        restored.count(L"legacy-20000")&&!restored.count(L"legacy-0")&&JournalArchive(active).Contains(L"legacy-0"),
        "oversized version 1 journal streams into bounded active history and archive");
    check(Data(L"stage3-journal.json")==active&&Restore().count(L"legacy-20000"),
        "legacy journal and its archive stay together after a second reopen");

    active=fixture(L"failure");
    rows.clear();insert(rows,item(L"baseline",L"完了",0));Journal(rows);
    auto baseline=read(active);
    auto archivePath=JournalSibling(active,L"stage3-journal-archive.sqlite");
    fs::create_directory(archivePath);
    insert(rows,item(L"alpha",L"完了",1,japanese));
    insert(rows,item(L"beta",L"完了",2,japanese));
    auto recovery=JournalSibling(active,L"stage3-journal-recovery.json");
    check(rejects([&]{Journal(rows);})&&read(active)==baseline&&fs::exists(recovery),
        "archive failure retains active file and the new recovery snapshot");
    fs::remove(archivePath);
    restored=Restore();
    check(restored.count(L"beta")&&!fs::exists(recovery)&&JournalArchive(active).Contains(L"alpha"),
        "reopening after clearing archive failure recovers without losing rows");

    active=fixture(L"replace-failure");
    rows.clear();insert(rows,item(L"baseline",L"完了",0));Journal(rows);
    baseline=read(active);
    {
        JournalHandle held;
        held.value=CreateFileW(active.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(held.value==INVALID_HANDLE_VALUE)winrt::throw_last_error();
        insert(rows,item(L"alpha",L"完了",1,japanese));
        insert(rows,item(L"beta",L"完了",2,japanese));
        check(rejects([&]{Journal(rows);})&&read(active)==baseline&&JournalArchive(active).Contains(L"alpha"),
            "active replacement failure retains original after archive commit");
    }
    restored=Restore();
    {
        JournalArchive archive(active);archive.Open();
        JournalArchive::Statement archived(archive,"SELECT COUNT(*) FROM completed");
        check(restored.count(L"beta")&&archived.Step()==SQLITE_ROW&&sqlite3_column_int(archived.query,0)==2,
            "retry after committed archive and failed replacement is idempotent");
    }

    active=fixture(L"old-fields");
    AtomicBytes(active,R"({"version":1,"items":[{"path":"old.png","state":"保留","reason":"","output":"","session":"","detected":"42","revision":""}]})");
    restored=Restore();
    check(restored.size()==1&&restored.at(L"old.png").retryAt==42&&!restored.at(L"old.png").slotKnown,
        "legacy record without optional fields restores with defaults");

    active=fixture(L"unfinished");
    rows.clear();insert(rows,item(L"wait-1",L"待機",1,japanese));
    insert(rows,item(L"hold-2",L"保留",2,japanese));
    recovery=JournalSibling(active,L"stage3-journal-recovery.json");
    check(rejects([&]{Journal(rows);})&&!fs::exists(active)&&fs::exists(recovery)&&
        rejects([&]{Restore();}),"unfinished-only overflow stops with recovery data retained");
    size_t count=0;ReadJournal(recovery,[&](std::string){++count;});
    check(count==2,"overflow recovery contains every unfinished row");

    active=fixture(L"broken");
    AtomicBytes(active,R"({"version":1,"items":[{)");
    baseline=read(active);
    check(rejects([&]{Restore();})&&read(active)==baseline,"corrupt input is reported and preserved");
}
