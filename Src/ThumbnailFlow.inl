bool OwnThumbnailRequest(const Job& job){return job.index>=0&&job.index<int(app.thumbnailRequests.size())&&job.cancelled&&app.thumbnailRequests[job.index]==job.cancelled;}

namespace {
constexpr unsigned ThumbnailRegistrationLimit=3;
void ReleaseThumbnailRequest(const Job& job,bool cancel=false){
    if(cancel&&job.cancelled)job.cancelled->store(true);
    if(OwnThumbnailRequest(job))app.thumbnailRequests[job.index].reset();
}
void ThumbnailCompletionStatus(){
    if(app.thumbnailBudgetLimited){Counts(L"キャッシュ上限により表示範囲の一部を保持しています。");return;}
    RECT client{};GetClientRect(app.list,&client);size_t visible=0,errors=0;
    auto ready=[&](int i){
        if(i<0||i>=int(app.files.size())||IsFolderItem(i))return true;
        RECT r{},intersection{};if(!ListView_GetItemRect(app.list,i,&r,LVIR_BOUNDS))return false;
        if(!IntersectRect(&intersection,&r,&client))return true;
        ++visible;if(!app.thumbnailDone[i])return false;if(app.thumbnailFailed[i])++errors;return true;
    };
    if(app.categoryMode&&ListView_IsGroupViewEnabled(app.list)){for(int i:app.wantedItems)if(!ready(i)){Counts(L"表示範囲のサムネイル読込み中…");return;}}
    else for(int i=app.wantedFirst;i<=app.wantedLast;++i)if(!ready(i)){Counts(L"表示範囲のサムネイル読込み中…");return;}
    if(visible)Counts(errors?L"表示範囲のサムネイル処理完了（読込み・表示エラー: "+std::to_wstring(errors)+L"枚）":L"表示範囲のサムネイル表示完了");
}
void MarkThumbnailFailure(int index){
    app.thumbnailDone[index]=true;app.thumbnailFailed[index]=true;++app.loaded;app.dirtyImageLabels.push_back(index);
    ArrangeImages();ListView_RedrawItems(app.list,index,index);
}
void RetryThumbnailRegistration(const Job& job){
    ReleaseThumbnailRequest(job);
    if(++app.thumbnailRegisterAttempts[job.index]<ThumbnailRegistrationLimit){
        Counts(L"サムネイルの一覧登録を再試行します（"+std::to_wstring(app.thumbnailRegisterAttempts[job.index])+L" / 2）");
        SetTimer(app.window,ThumbnailTimer,60,nullptr);
    }else{MarkThumbnailFailure(job.index);Counts(L"サムネイルの一覧登録に3回失敗しました。画像欄の表示エラーを確認してください。");ThumbnailCompletionStatus();}
}
}

void AcceptThumbnailResult(Result& result){
    auto& job=result.job;
    if(!OwnThumbnailRequest(job))return;
    if(!WantedThumbnail(job.index)||app.thumbnailDone[job.index]){ReleaseThumbnailRequest(job);return;}
    if(result.error.empty()&&(result.pixels.data.empty()||!result.pixels.width||!result.pixels.height))result.error=L"サムネイルの画素を取得できません。";
    if(!result.error.empty()){
        ReleaseThumbnailRequest(job);MarkThumbnailFailure(job.index);
        if(SidePreviewEnabled()&&job.index==app.selected&&!app.previewDedicated){app.previewFailed=true;++app.previewRevision;app.previewPixels={};app.metadataReady=false;UpdateEditorControls();InvalidateRect(app.preview,nullptr,TRUE);}
        ThumbnailCompletionStatus();return;
    }
    int slot=app.itemSlots[job.index];
    if(slot<0||slot>=int(app.slotOwners.size())||app.slotOwners[slot]!=job.index){
        slot=-1;for(int i=0;i<int(app.slotOwners.size());++i)if(app.slotOwners[i]<0){slot=i;break;}
        if(slot<0&&app.slotOwners.size()<app.slotLimit)slot=int(app.slotOwners.size());
        if(slot<0)for(int i=0;i<app.slotLimit;++i)if(!WantedThumbnail(app.slotOwners[i])){slot=i;break;}
    }
    if(slot<0){RetryThumbnailRegistration(job);return;}
    auto allowed=[&](int stage){return !app.thumbnailRegistrationAllowed||app.thumbnailRegistrationAllowed(job.index,stage);};
    HBITMAP bitmap=nullptr,mask=nullptr;
    try{bitmap=allowed(0)?Thumbnail(result.pixels,app.activeThumbnailWidth):nullptr;if(bitmap)mask=EmptyThumbnailMask(bitmap);}
    catch(...){if(mask)DeleteObject(mask);if(bitmap)DeleteObject(bitmap);RetryThumbnailRegistration(job);return;}
    if(!bitmap){RetryThumbnailRegistration(job);return;}
    int image=slot+1;
    bool registered=allowed(1)&&(image>=ImageList_GetImageCount(app.thumbs)?ImageList_Add(app.thumbs,bitmap,mask)==image:ImageList_Replace(app.thumbs,image,bitmap,mask)!=FALSE);
    if(mask)DeleteObject(mask);DeleteObject(bitmap);
    if(!registered){RetryThumbnailRegistration(job);return;}
    if(slot==int(app.slotOwners.size()))app.slotOwners.push_back(-1);
    int owner=app.slotOwners[slot];
    if(owner>=0&&owner!=job.index){
        LVITEMW old{};old.mask=LVIF_IMAGE;old.iItem=owner;old.iImage=0;ListView_SetItem(app.list,&old);
        app.itemSlots[owner]=-1;app.thumbnailDone[owner]=false;
    }
    app.slotOwners[slot]=-1;app.itemSlots[job.index]=-1;
    LVITEMW item{};item.mask=LVIF_IMAGE;item.iItem=job.index;item.iImage=image;
    if(!allowed(2)||!ListView_SetItem(app.list,&item)){RetryThumbnailRegistration(job);return;}
    app.slotOwners[slot]=job.index;app.itemSlots[job.index]=slot;app.thumbnailKeys[job.index]=job.sourceKey;
    bool retried=app.thumbnailRegisterAttempts[job.index]>0;
    app.thumbnailDone[job.index]=true;app.thumbnailFailed[job.index]=false;app.thumbnailRegisterAttempts[job.index]=0;++app.loaded;ReleaseThumbnailRequest(job);
    if(retried){app.dirtyImageLabels.push_back(job.index);ArrangeImages();}
    if(SidePreviewEnabled()&&job.index==app.selected&&!app.previewDedicated){++app.previewRevision;app.previewPixels=std::move(result.pixels);perf::Retain(app.previewPixels);InvalidateRect(app.preview,nullptr,TRUE);UpdateEditorControls();}
    ThumbnailCompletionStatus();
}
