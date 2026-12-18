#include "MyListInternal.h"
#include "MyListGrid.h"
#include "ImageDecode.h"
#include "ImageGridAppearance.h"
#include "Performance.h"
namespace mylist {
Grid::Grid(HWND parent,int id,std::shared_ptr<Store> value):store(std::move(value)){
 list=CreateImageGrid(parent,id,true);Need(list!=nullptr,"画像一覧を作成できません。");
 width=app.activeThumbnailWidth;dark=ThemeIsDark();tile=app.hideFileNames;font=UiFont();Images();worker=std::thread([this]{Run();});
}
Grid::~Grid(){
 {std::lock_guard<std::mutex> lock(mutex);stopping=true;++epoch;jobs.clear();if(active)active->Cancel();}wake.notify_all();
 if(worker.joinable())worker.join();if(IsWindow(list))ListView_SetImageList(list,nullptr,LVSIL_NORMAL);if(images)ImageList_Destroy(images);
}
void Grid::Images(){
 SetImageGridSpacing(list,width,tile);
 // Reserve before creating native image storage; actual allocation is measured as in the viewer.
 int count=int(std::min<uint64_t>(128,AvailableRam()/4/std::max(1,width*ThumbnailHeight(width)*8)));
 count=std::max(0,count);auto reserve=ReserveRam(uint64_t(count+5)*width*ThumbnailHeight(width)*8,false);
 if(!reserve)return;
 auto next=ImageList_Create(width,ThumbnailHeight(width),ILC_COLOR32,1,std::max(1,count));
 if(!next)return;auto bitmap=Thumbnail({},width);bool ok=bitmap&&ImageList_Add(next,bitmap,nullptr)==0&&ImageList_SetImageCount(next,count+1);if(bitmap)DeleteObject(bitmap);
 size_t bytes=0;try{if(ok)bytes=ImageListBytes(next);}catch(...){ok=false;}
 if(!ok||bytes>reserve->bytes){ImageList_Destroy(next);return;}
 ShrinkReservation(reserve,bytes);auto old=ListView_SetImageList(list,next,LVSIL_NORMAL);images=next;imageRam=std::move(reserve);if(old)ImageList_Destroy(old);owners.assign(count,-1);
}
void Grid::Labels(){
 auto dc=GetDC(list);if(!dc)return;auto old=SelectObject(dc,UiFont());
 for(size_t i=0;i<rows.size();++i){auto text=ImageGridLabel(dc,fs::path(rows[i].path).filename().wstring(),width,tile);ListView_SetItemText(list,int(i),0,text.data());}
 SelectObject(dc,old);ReleaseDC(list,dc);
}
void Grid::Reset(const std::vector<Item>& value){
 {std::lock_guard<std::mutex> lock(mutex);++epoch;jobs.clear();results.clear();if(active)active->Cancel();}
 rows=value;slots.assign(rows.size(),-1);wanted.assign(rows.size(),false);requested.assign(rows.size(),false);states.assign(rows.size(),L"参照確認中");std::fill(owners.begin(),owners.end(),-1);
 SendMessageW(list,WM_SETREDRAW,FALSE,0);ListView_DeleteAllItems(list);
 for(size_t i=0;i<rows.size();++i){LVITEMW row{};row.mask=LVIF_TEXT|LVIF_IMAGE;row.iItem=int(i);row.pszText=const_cast<wchar_t*>(L"");row.iImage=0;ListView_InsertItem(list,&row);}Labels();
 SendMessageW(list,WM_SETREDRAW,TRUE,0);ListView_Arrange(list,LVA_DEFAULT);InvalidateRect(list,nullptr,TRUE);nextSchedule=0;
}
void Grid::Appearance(){
 if(width==app.activeThumbnailWidth&&dark==ThemeIsDark()&&tile==app.hideFileNames&&font==UiFont())return;
 int anchor=-1;LONG offset=0;for(size_t i=0;i<rows.size();++i){RECT r{};if(ListView_GetItemRect(list,int(i),&r,LVIR_BOUNDS)&&r.bottom>0){anchor=int(i);offset=r.top;break;}}
 width=app.activeThumbnailWidth;dark=ThemeIsDark();tile=app.hideFileNames;font=UiFont();
 SendMessageW(list,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
 {std::lock_guard<std::mutex> lock(mutex);++epoch;jobs.clear();results.clear();if(active)active->Cancel();}
 auto old=ListView_SetImageList(list,nullptr,LVSIL_NORMAL);if(old)ImageList_Destroy(old);images=nullptr;imageRam.reset();owners.clear();Images();
 slots.assign(rows.size(),-1);requested.assign(rows.size(),false);wanted.assign(rows.size(),false);nextSchedule=0;
 for(size_t i=0;i<rows.size();++i){LVITEMW item{};item.mask=LVIF_IMAGE;item.iItem=int(i);item.iImage=0;ListView_SetItem(list,&item);}Labels();ListView_Arrange(list,LVA_DEFAULT);
 RECT r{};if(anchor>=0&&ListView_GetItemRect(list,anchor,&r,LVIR_BOUNDS))ListView_Scroll(list,0,r.top-offset);InvalidateRect(list,nullptr,TRUE);
}
void Grid::Schedule(){
 if(!images||owners.empty())return;RECT client{};GetClientRect(list,&client);std::vector<bool> visible(rows.size(),false);
 for(size_t i=0;i<rows.size();++i){RECT r{};if(ListView_GetItemRect(list,int(i),&r,LVIR_BOUNDS)&&r.bottom>=0&&r.top<client.bottom)visible[i]=true;}
 size_t allowed=owners.size();int selected=ListView_GetNextItem(list,-1,LVNI_FOCUSED);if(selected>=0&&size_t(selected)<visible.size()&&visible[selected]&&allowed)--allowed;
 for(size_t i=0;i<visible.size();++i)if(visible[i]&&int(i)!=selected){if(allowed)--allowed;else visible[i]=false;}
 wanted=visible;std::lock_guard<std::mutex> lock(mutex);
 for(auto i=jobs.begin();i!=jobs.end();)if(i->row>=visible.size()||!visible[i->row]){if(i->row<requested.size())requested[i->row]=false;i=jobs.erase(i);}else ++i;
 if(active&&activeRow>=0&&size_t(activeRow)<visible.size()&&!visible[activeRow])active->Cancel();
 for(size_t i=0;i<rows.size();++i)if(visible[i]&&slots[i]==-1&&!requested[i]){requested[i]=true;jobs.push_back({rows[i],i,epoch.load()});}wake.notify_one();
}
void Grid::Run(){
 auto hr=RoInitialize(RO_INIT_MULTITHREADED);
 for(;;){Job job;auto progress=std::make_shared<Progress>();{
  std::unique_lock<std::mutex> lock(mutex);wake.wait(lock,[&]{return stopping||!jobs.empty();});if(stopping)break;job=jobs.front();jobs.pop_front();active=progress;activeRow=int(job.row);}
  Ready result{job.row,job.epoch};try{
   auto check=[&]{progress->Check();if(epoch.load()!=job.epoch)throw std::runtime_error("画像一覧の要求が変更されました。");};
   perf::Context context(perf::Priority::Visible,check);IoThread io(*progress);auto source=store->Resolve(job.item,*progress);result.status=source.message;
   auto key=ThumbnailCache::Key(source.path.wstring());auto ticket=app.cache.Ticket();
   // Cached thumbnails are always bounded to the viewer's 256px cache format.
   auto memory=ReserveRam(2*256*256*4);bool cached=false;
   if(memory){cached=app.cache.Get(key,result.pixels);if(!cached)cached=app.disk.Get(key+L"|256x256|v2",result.pixels);if(cached){Need(result.pixels.data.size()<=memory->bytes,"サムネイル容量が範囲外です。");result.pixels.ram=memory;ShrinkReservation(memory,result.pixels.data.size(),false);}}
   if(!cached){memory.reset();image::Request request;request.path=source.path;request.width=request.height=256;request.pixelLimit=0;request.legacyWebPLimits=false;request.check=check;result.pixels=image::Load(request).pixels;}
   check();app.cache.Put(key,result.pixels,ticket);
  }catch(const std::exception& e){result.pixels={};result.status=winrt::to_hstring(e.what()).c_str();}catch(...){result.pixels={};result.status=L"画像を読み込めません。";}
  result.cancelled=progress->cancel.load();{std::unique_lock<std::mutex> lock(mutex);wake.wait(lock,[&]{return stopping||epoch.load()!=job.epoch||results.size()<2;});if(!stopping&&epoch.load()==job.epoch)results.push_back(std::move(result));active.reset();activeRow=-1;}
 }
 if(SUCCEEDED(hr))RoUninitialize();
}
void Grid::Poll(){
 Appearance();std::deque<Ready> ready;{std::lock_guard<std::mutex> lock(mutex);ready.swap(results);}wake.notify_all();
 for(auto& item:ready){if(item.epoch!=epoch||item.row>=rows.size())continue;requested[item.row]=false;if(item.cancelled)continue;states[item.row]=item.status;ListView_RedrawItems(list,int(item.row),int(item.row));
  if(item.pixels.data.empty()){slots[item.row]=-2;continue;}
  if(!wanted[item.row])continue;
  auto at=std::find(owners.begin(),owners.end(),-1);
  if(at==owners.end())at=std::find_if(owners.begin(),owners.end(),[&](int owner){return owner>=0&&!wanted[owner];});
  if(at==owners.end())continue;int slot=int(at-owners.begin());if(*at>=0){slots[*at]=-1;LVITEMW old{};old.mask=LVIF_IMAGE;old.iItem=*at;old.iImage=0;ListView_SetItem(list,&old);}
  auto bitmap=Thumbnail(item.pixels,width);if(!bitmap)continue;bool added=ImageList_Replace(images,slot+1,bitmap,nullptr)!=FALSE;DeleteObject(bitmap);if(!added)continue;
  *at=int(item.row);slots[item.row]=slot;LVITEMW row{};row.mask=LVIF_IMAGE;row.iItem=int(item.row);row.iImage=slot+1;ListView_SetItem(list,&row);
 }
 if(GetTickCount64()>=nextSchedule){nextSchedule=GetTickCount64()+150;Schedule();}
}
std::wstring Grid::State(size_t row)const{return row<states.size()?states[row]:L"";}
LRESULT Grid::Draw(NMLVCUSTOMDRAW* draw){
 if(draw->nmcd.dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW|CDRF_NOTIFYPOSTPAINT;
 if(draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){draw->clrText=ThemeForeground();draw->clrTextBk=UsesBackdrop(list)?ThemeBackground():ThemeListBackground(list);return CDRF_DODEFAULT;}
 if(draw->nmcd.dwDrawStage==CDDS_POSTPAINT){
  RECT client{};GetClientRect(list,&client);auto dc=draw->nmcd.hdc;int saved=SaveDC(dc);SelectObject(dc,UiFont());SetBkMode(dc,TRANSPARENT);
  for(size_t i=0;i<rows.size();++i){RECT icon{};if(!ListView_GetItemRect(list,int(i),&icon,LVIR_ICON)||icon.bottom<0||icon.top>=client.bottom)continue;
   bool selected=(ListView_GetItemState(list,int(i),LVIS_SELECTED)&LVIS_SELECTED)!=0;
   if(images&&slots[i]>=0)ImageList_Draw(images,slots[i]+1,dc,icon.left,icon.top,selected?ILD_SELECTED:ILD_NORMAL);
   if(!tile){RECT label{};if(ListView_GetItemRect(list,int(i),&label,LVIR_LABEL)){label.left=icon.left;label.right=icon.right;if(selected)FillRect(dc,&label,ThemeSelectionBrush());else{SetDCBrushColor(dc,UsesBackdrop(list)?ThemeBackground():ThemeListBackground(list));FillRect(dc,&label,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));}SetTextColor(dc,selected?ThemeSelectionText():ThemeForeground());auto name=ImageGridLabel(dc,fs::path(rows[i].path).filename().wstring(),width,false);DrawTextW(dc,name.c_str(),-1,&label,DT_CENTER|DT_SINGLELINE|DT_NOPREFIX);if(GetFocus()==list&&(ListView_GetItemState(list,int(i),LVIS_FOCUSED)&LVIS_FOCUSED))DrawFocusRect(dc,&label);}}
   SetTextColor(dc,ThemeForeground());
   auto badge=[&](const std::wstring& text,bool bottom){SIZE size{};GetTextExtentPoint32W(dc,text.c_str(),int(text.size()),&size);int w=std::min<LONG>(size.cx+4,(icon.right-icon.left)/2),h=std::min<LONG>(size.cy+2,icon.bottom-icon.top-6);RECT r=bottom?RECT{icon.right-w-3,icon.bottom-h-3,icon.right-3,icon.bottom-3}:RECT{icon.left+3,icon.top+3,icon.left+w+3,icon.top+h+3};FillRect(dc,&r,ThemeBrush());DrawTextW(dc,text.c_str(),-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);};
   auto state=State(i);auto status=slots[i]==-2?L"失":state.find(L"参照切れ")!=state.npos?L"切":state==L"参照確認中"?L"待":state.find(L"キャッシュ")!=state.npos?L"保":L"原";
   badge(std::to_wstring(i+1),false);badge(status,true);DrawImageGridSelection(dc,list,int(i),tile);
  }RestoreDC(dc,saved);
 }
 return CDRF_DODEFAULT;
}
}