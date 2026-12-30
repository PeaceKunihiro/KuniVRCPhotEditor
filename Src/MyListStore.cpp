#include "MyListInternal.h"
#include <chrono>
namespace mylist {
namespace {
constexpr const char* ItemColumns="id,list_id,position,registered,generation,path,revision,sha,date";
Item Row(Query& q){return {q.I(0),q.I(1),q.I(2),q.I(3),q.I(4),q.T(5),q.T(6),q.T(7),q.T(8)};}
Id Now(){return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();}
int Integer(const JsonObject& o,const wchar_t* key,int initial,int lo,int hi){if(!o.HasKey(key))return initial;auto n=o.GetNamedNumber(key);Need(std::isfinite(n)&&floor(n)==n&&n>=lo&&n<=hi,"マイリスト設定の値が範囲外です。");return int(n);}
void Publish(const fs::path& from,const fs::path& to){PlainAncestors(to.parent_path());Need(!fs::exists(to),"確定先は既に存在します。");winrt::check_bool(MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_WRITE_THROUGH));}
}
void Progress::Check()const{Need(!cancel,"マイリスト処理を中止しました。");}
void Progress::Cancel(){cancel=true;std::lock_guard<std::mutex> l(ioMutex);if(io)CancelSynchronousIo(io);}
void Progress::RegisterThread(){std::lock_guard<std::mutex> l(ioMutex);if(io)CloseHandle(io);io=nullptr;DuplicateHandle(GetCurrentProcess(),GetCurrentThread(),GetCurrentProcess(),&io,0,FALSE,DUPLICATE_SAME_ACCESS);}
void Progress::UnregisterThread(){std::lock_guard<std::mutex> l(ioMutex);if(io)CloseHandle(io);io=nullptr;}
Progress::~Progress(){UnregisterThread();}
std::wstring EncodePlayback(const Playback& p){JsonObject o;for(auto& pair:std::vector<std::pair<std::wstring,int>>{{L"order",p.order},{L"seconds",p.seconds},{L"effect",p.effect},{L"milliseconds",p.milliseconds},{L"fps",p.fps}})o.Insert(pair.first,JsonValue::CreateNumberValue(pair.second));o.Insert(L"random",JsonValue::CreateBooleanValue(p.random));o.Insert(L"repeat",JsonValue::CreateBooleanValue(p.repeat));o.Insert(L"presentation",JsonValue::CreateBooleanValue(p.presentation));return std::wstring(o.Stringify());}
Playback DecodePlayback(const std::wstring& s)try{auto o=JsonObject::Parse(s);Playback p;p.order=Integer(o,L"order",0,0,5);p.seconds=Integer(o,L"seconds",5,1,3600);p.effect=Integer(o,L"effect",0,0,2);p.milliseconds=Integer(o,L"milliseconds",500,100,10000);p.fps=Integer(o,L"fps",15,5,60);Need(p.fps%5==0,"FPSは5刻みで指定してください。");p.random=o.GetNamedBoolean(L"random",false);p.repeat=o.GetNamedBoolean(L"repeat",false);p.presentation=o.GetNamedBoolean(L"presentation",false);return p;}catch(const winrt::hresult_error&){throw std::runtime_error("マイリスト再生設定が不正です。DBを保全して確認してください。");}
Config LoadConfig(const fs::path& root)try{bool legacy=false;auto text=ReadSettingsSection(root,L"mylist",L"",legacy);if(text.empty())return {};auto o=JsonObject::Parse(winrt::to_hstring(text));Config c;c.mode=Integer(o,L"mode",0,0,2);c.gib=Integer(o,L"gib",4,1,1024);c.vramMiB=Integer(o,L"vramMiB",150,16,4096);c.automatic=o.GetNamedBoolean(L"automatic",false);return c;}catch(const winrt::hresult_error&){throw std::runtime_error("マイリスト設定が不正です。保存内容を保全して確認してください。");}
std::string EncodeConfig(const Config& c){
    Need(c.mode>=0&&c.mode<=2&&c.gib>=1&&c.gib<=1024&&c.vramMiB>=16&&c.vramMiB<=4096,"マイリスト容量設定が範囲外です。");
    JsonObject o;
    o.Insert(L"mode",JsonValue::CreateNumberValue(c.mode));
    o.Insert(L"gib",JsonValue::CreateNumberValue(c.gib));
    o.Insert(L"vramMiB",JsonValue::CreateNumberValue(c.vramMiB));
    o.Insert(L"automatic",JsonValue::CreateBooleanValue(c.automatic));
    return winrt::to_string(o.Stringify());
}
void SaveConfig(const fs::path& root,const Config& c){WriteSettingsSection(root,L"mylist",EncodeConfig(c));}
std::wstring ImageDate(const fs::path& path){return ReadPhotoSummary(path.wstring()).values[3];}
struct Pin {std::weak_ptr<Store> store;std::wstring sha;std::unique_ptr<ThumbnailSource> source;~Pin(){source.reset();if(auto s=store.lock())s->Release(sha);}};
void Store::Release(const std::wstring& sha){std::lock_guard<std::recursive_mutex> l(mutex);auto i=pins.find(sha);if(i!=pins.end()&&!--i->second){pins.erase(i);if(eraseWhenIdle.count(sha))try{Collect(sha);}catch(...){}}}
Store::Store(const fs::path& root,Config cfg):config(cfg){
 folder=root/L"Data"/L"MyLists";cache=folder/L"cache";stage=folder/L"stage";Directory(folder);Directory(cache);Directory(stage);
 auto lock=folder/L"owner.lock";Need(!fs::exists(lock)||Plain(lock),"マイリスト所有マーカーがリンクです。");owner=CreateFileW(lock.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);Need(owner!=INVALID_HANDLE_VALUE,"マイリストは別のプロセスで使用中です。");
 try{File view;Need(DuplicateHandle(GetCurrentProcess(),owner,GetCurrentProcess(),&view.h,0,FALSE,DUPLICATE_SAME_ACCESS)!=FALSE,"所有マーカーを確認できません。");auto size=view.Size();if(!size){view.Write("KPEMYL01",8);view.Flush();}else{char marker[8]{};Need(size==8,"マイリスト所有マーカーが不正です。");view.Read(marker,8);Need(memcmp(marker,"KPEMYL01",8)==0,"マイリスト所有マーカーが不正です。");}
  for(auto name:{L"mylist.sqlite",L"mylist.sqlite-journal",L"mylist.sqlite-wal",L"mylist.sqlite-shm"})Need(!fs::exists(folder/name)||Plain(folder/name),"マイリストDBがリンクです。");
  SqlCheck(sqlite3_open16((folder/L"mylist.sqlite").c_str(),&db));sqlite3_busy_timeout(db,500);sqlite3_limit(db,SQLITE_LIMIT_LENGTH,8*1024*1024);
  auto version=Number(db,"PRAGMA user_version");Need(version==0||version==1,"未対応のマイリストDB形式です。");{Query q(db,"PRAGMA quick_check(1)");Need(q.Step()==SQLITE_ROW&&q.T(0)==L"ok","マイリストDBが破損しています。元のDBを保全してください。");}
  Sql(db,"PRAGMA foreign_keys=ON; PRAGMA journal_mode=DELETE; PRAGMA synchronous=FULL; CREATE TABLE IF NOT EXISTS lists(id INTEGER PRIMARY KEY AUTOINCREMENT,name TEXT NOT NULL,settings TEXT NOT NULL); CREATE TABLE IF NOT EXISTS items(id INTEGER PRIMARY KEY AUTOINCREMENT,list_id INTEGER NOT NULL REFERENCES lists(id) ON DELETE CASCADE,position INTEGER NOT NULL,registered INTEGER NOT NULL,generation INTEGER NOT NULL,path TEXT NOT NULL,revision TEXT NOT NULL,sha TEXT NOT NULL,date TEXT NOT NULL); CREATE INDEX IF NOT EXISTS list_order ON items(list_id,position,id); CREATE INDEX IF NOT EXISTS item_sha ON items(sha); CREATE TABLE IF NOT EXISTS assets(sha TEXT PRIMARY KEY,size INTEGER NOT NULL,used INTEGER NOT NULL); CREATE TABLE IF NOT EXISTS operations(id TEXT PRIMARY KEY,kind INTEGER NOT NULL,item INTEGER NOT NULL,generation INTEGER NOT NULL,source TEXT NOT NULL,target TEXT NOT NULL,sha TEXT NOT NULL,phase INTEGER NOT NULL); PRAGMA user_version=1;");Recover();
 }catch(...){if(db){sqlite3_close_v2(db);db=nullptr;}CloseHandle(owner);owner=INVALID_HANDLE_VALUE;throw;}
}
Store::~Store(){if(db)sqlite3_close_v2(db);if(owner!=INVALID_HANDLE_VALUE)CloseHandle(owner);}
void Store::Configure(Config c){std::lock_guard<std::recursive_mutex> l(mutex);config=c;}
Config Store::Configuration(){std::lock_guard<std::recursive_mutex> l(mutex);return config;}
std::vector<List> Store::Lists(){std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"SELECT id,name,settings FROM lists ORDER BY id");std::vector<List> out;while(q.Step()==SQLITE_ROW)out.push_back({q.I(0),q.T(1),DecodePlayback(q.T(2))});return out;}
std::vector<Item> Store::Items(Id id,int order){std::lock_guard<std::recursive_mutex> l(mutex);const char* orders[]{"position,id","position DESC,id DESC","registered,id","registered DESC,id DESC","date='',date,position,id","date='',date DESC,position DESC,id DESC"};Need(order>=0&&order<6,"不正な表示順です。");auto sql=std::string("SELECT ")+ItemColumns+" FROM items WHERE list_id=? ORDER BY "+orders[order];Query q(db,sql.c_str());q.I(1,id);std::vector<Item> out;while(q.Step()==SQLITE_ROW)out.push_back(Row(q));if(order>=4){std::map<Id,stage3::Time> dates;for(auto& item:out){auto value=item.date.substr(0,item.date.find(L'（'));if(value.size()==10)value+=L"T00:00:00";auto dot=value.find(L'.');if(dot!=value.npos){size_t end=dot+1;while(end<value.size()&&iswdigit(value[end]))++end;if(end-dot-1>7)value.erase(dot+8,end-dot-8);}dates[item.id]=stage3::ParseTime(value);}std::stable_sort(out.begin(),out.end(),[&](auto& a,auto& b){auto x=dates[a.id],y=dates[b.id];if(!x||!y)return x!=0&&y==0;if(x==y)return a.position<b.position;return order==4?x<y:x>y;});}return out;}
Item Store::Get(Id id){std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,(std::string("SELECT ")+ItemColumns+" FROM items WHERE id=?").c_str());q.I(1,id);Need(q.Step()==SQLITE_ROW,"登録項目は存在しません。");return Row(q);}
bool Store::Current(Id id,Id gen){std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"SELECT generation FROM items WHERE id=?");q.I(1,id);return q.Step()==SQLITE_ROW&&q.I(0)==gen;}
Id Store::Create(const std::wstring& name,Playback p){std::lock_guard<std::recursive_mutex> l(mutex);auto json=EncodePlayback(p);DecodePlayback(json);Query q(db,"INSERT INTO lists(name,settings) VALUES(?,?)");q.T(1,NewName(name));q.T(2,json);q.Step();return sqlite3_last_insert_rowid(db);}
void Store::Rename(Id id,const std::wstring& name){std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"UPDATE lists SET name=? WHERE id=?");q.T(1,NewName(name));q.I(2,id);q.Step();}
void Store::RemoveList(Id id){std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"DELETE FROM lists WHERE id=?");q.I(1,id);q.Step();}
void Store::Settings(Id id,const Playback& p){std::lock_guard<std::recursive_mutex> l(mutex);auto json=EncodePlayback(p);DecodePlayback(json);Query q(db,"UPDATE lists SET settings=? WHERE id=?");q.T(1,json);q.I(2,id);q.Step();}
size_t Store::Add(Id list,const std::vector<std::wstring>& paths,Progress& p){
 size_t added=0;
 for(auto& path:paths){p.Check();Need(ImageExtension(path),"登録できる画像はPNG／JPEG／WebPです。");PlainAncestors(path);ThumbnailSource source(path);auto revision=MdbRevision(path),date=ImageDate(path);p.Check();Need(revision==MdbRevision(path),"登録中に原画像が変更されました。");
  std::lock_guard<std::recursive_mutex> l(mutex);Transaction tx(db);Query exists(db,"SELECT 1 FROM items WHERE list_id=? AND path=? COLLATE NOCASE");exists.I(1,list);exists.T(2,fs::absolute(path).lexically_normal().wstring());if(exists.Step()==SQLITE_ROW)continue;
  Query count(db,"SELECT COUNT(*),COALESCE(MAX(position),0) FROM items WHERE list_id=?");count.I(1,list);count.Step();Need(count.I(0)<1000,"リストは1,000件までです。");
  Query q(db,"INSERT INTO items(list_id,position,registered,generation,path,revision,sha,date) VALUES(?,?,?,1,?,?,'',?)");q.I(1,list);q.I(2,count.I(1)+1);q.I(3,Now());q.T(4,fs::absolute(path).lexically_normal().wstring());q.T(5,revision);q.T(6,date);q.Step();tx.Commit();++p.done;++added;
 }
 return added;
}
void Store::RemoveItem(Id id){std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"DELETE FROM items WHERE id=?");q.I(1,id);q.Step();}
void Store::Move(Id id,int delta){std::lock_guard<std::recursive_mutex> l(mutex);auto item=Get(id);auto rows=Items(item.list);auto at=std::find_if(rows.begin(),rows.end(),[&](auto& e){return e.id==id;});auto i=at-rows.begin(),j=i+delta;if(at==rows.end()||j<0||j>=int64_t(rows.size()))return;auto moved=rows[size_t(i)];rows.erase(rows.begin()+i);rows.insert(rows.begin()+j,moved);Transaction tx(db);for(size_t n=0;n<rows.size();++n){Query q(db,"UPDATE items SET position=? WHERE id=?");q.I(1,n+1);q.I(2,rows[n].id);q.Step();}tx.Commit();}
void Store::Specify(Id id,const fs::path& path,Progress& p){SpecifyMany({{id,path.wstring()}},p);}
void Store::SpecifyMany(const std::vector<std::pair<Id,std::wstring>>& changes,Progress& p){
 struct Change{Item item;std::wstring path,revision,date;};std::vector<Change> ready;
 for(auto& c:changes){p.Check();auto item=Get(c.first);Change value{item,c.second};if(!c.second.empty()){Need(ImageExtension(c.second),"参照できないアドレスです（非対応形式）。");PlainAncestors(c.second);ThumbnailSource source(c.second);auto ram=ReserveDecode(c.second,64,64,p);DecodeImage(c.second,64,64,ram->bytes,p);value.path=fs::absolute(c.second).lexically_normal().wstring();value.revision=MdbRevision(value.path);value.date=ImageDate(value.path);}ready.push_back(std::move(value));}
 std::lock_guard<std::recursive_mutex> l(mutex);Transaction tx(db);for(auto& c:ready){p.Check();Need(Current(c.item.id,c.item.generation),"参照先が変更されたため指定をやり直してください。");if(c.path.empty()){Query q(db,"UPDATE items SET sha='',generation=generation+1 WHERE id=?");q.I(1,c.item.id);q.Step();}else{Need(c.revision==MdbRevision(c.path),"指定中に画像が変更されました。");Query q(db,"UPDATE items SET path=?,revision=?,sha='',date=?,generation=generation+1 WHERE id=?");q.T(1,c.path);q.T(2,c.revision);q.T(3,c.date);q.I(4,c.item.id);q.Step();}}tx.Commit();for(auto& c:ready)Collect(c.item.sha);
}
CacheStatus Store::Status(){std::lock_guard<std::recursive_mutex> l(mutex);CacheStatus s;s.bytes=uint64_t(Number(db,"SELECT COALESCE(SUM(size),0) FROM assets"));uint64_t actual=0;for(auto& entry:fs::directory_iterator(cache)){Need(Plain(entry.path())&&entry.is_regular_file(),"キャッシュ領域に想定外のデータがあります。");actual+=entry.file_size();}for(auto& entry:fs::directory_iterator(stage))if(entry.is_regular_file()&&Plain(entry.path())&&entry.path().extension()==L".tmp")actual+=entry.file_size();s.bytes=std::max(s.bytes,actual);s.files=size_t(Number(db,"SELECT COUNT(*) FROM assets"));s.protectedFiles=pins.size();if(config.mode==1)s.limit=uint64_t(config.gib)*GiB;else if(config.mode==0){std::error_code ec;auto free=fs::space(folder,ec).available;uint64_t usable=ec?0:free>GiB?free-GiB:0;s.limit=std::min<uint64_t>(4*GiB,s.bytes+usable);}return s;}
void Store::Trim(uint64_t incoming,Progress& p){
 std::vector<std::pair<std::wstring,uint64_t>> candidates;{std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"SELECT sha,size FROM assets ORDER BY used,sha");while(q.Step()==SQLITE_ROW)candidates.push_back({q.T(0),uint64_t(q.I(1))});}
 for(auto& c:candidates){p.Check();auto status=Status();if(status.bytes<=status.limit&&incoming<=status.limit-status.bytes)return;
  std::vector<Item> refs;{std::lock_guard<std::recursive_mutex> l(mutex);if(pins.count(c.first))continue;Query q(db,(std::string("SELECT ")+ItemColumns+" FROM items WHERE sha=?").c_str());q.T(1,c.first);while(q.Step()==SQLITE_ROW)refs.push_back(Row(q));}
  std::vector<std::unique_ptr<ThumbnailSource>> guards;bool safe=true;for(auto& item:refs)try{p.Check();PlainAncestors(item.path);auto source=std::make_unique<ThumbnailSource>(item.path);if(item.revision!=MdbRevision(item.path)||Hex(source->Digest([&]{return !p.cancel;}))!=c.first){safe=false;break;}guards.push_back(std::move(source));}catch(...){p.Check();safe=false;break;}if(!safe)continue;
  std::lock_guard<std::recursive_mutex> l(mutex);if(pins.count(c.first))continue;Query count(db,"SELECT COUNT(*) FROM items WHERE sha=?");count.T(1,c.first);count.Step();if(size_t(count.I(0))!=refs.size())continue;
  for(auto& item:refs)if(!Current(item.id,item.generation)||Get(item.id).sha!=c.first){safe=false;break;}if(!safe)continue;
  auto file=cache/(c.first+L".bin");if(fs::exists(file)&&(!Plain(file)||!DeleteFileW(file.c_str())))continue;Transaction tx(db);Query clear(db,"UPDATE items SET sha='',generation=generation+1 WHERE sha=?");clear.T(1,c.first);clear.Step();Query remove(db,"DELETE FROM assets WHERE sha=?");remove.T(1,c.first);remove.Step();tx.Commit();verified.erase(c.first);
 }
 auto s=Status();Need(s.bytes<=s.limit&&incoming<=s.limit-s.bytes,"容量不足です。参照切れ画像は保護しています。復元・削除・指定で整理してください。");
}
void Store::Bind(const Item& item,const std::wstring& sha,const std::wstring& revision){Need(Current(item.id,item.generation),"古いキャッシュ生成結果を破棄しました。");Query q(db,"UPDATE items SET sha=?,revision=?,generation=generation+CASE WHEN revision<>? THEN 1 ELSE 0 END WHERE id=? AND generation=?");q.T(1,sha);q.T(2,revision);q.T(3,revision);q.I(4,item.id);q.I(5,item.generation);q.Step();}
bool Store::CacheItem(Id id,Progress& p){
 auto item=Get(id);{std::lock_guard<std::recursive_mutex> l(mutex);if(config.mode==2)return false;}
 p.Check();PlainAncestors(item.path);ThumbnailSource source(item.path);auto revision=MdbRevision(item.path);auto sha=Hex(source.Digest([&]{return !p.cancel&&Current(id,item.generation);}));Need(Current(id,item.generation),"生成要求が変更されました。");
 {std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"SELECT size FROM assets WHERE sha=?");q.T(1,sha);if(q.Step()==SQLITE_ROW&&fs::exists(cache/(sha+L".bin"))){Need(Hash(cache/(sha+L".bin"),p)==sha,"保持キャッシュが破損しています。復元・指定を確認してください。");Bind(item,sha,revision);return true;}}
 Trim(source.size,p);auto op=Unique();auto temp=stage/(op+L".tmp"),target=cache/(sha+L".bin");{std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"INSERT INTO operations VALUES(?,0,?,?,?,?,?,0)");q.T(1,op);q.I(2,id);q.I(3,item.generation);q.T(4,item.path);q.T(5,target.wstring());q.T(6,sha);q.Step();}
 if(fault)fault("prepared");auto copied=CopyVerified(item.path,temp,p,[&]{return Current(id,item.generation);});Need(copied==sha&&revision==MdbRevision(item.path),"キャッシュ生成中に画像が変更されました。");p.Check();
 std::lock_guard<std::recursive_mutex> l(mutex);Need(Current(id,item.generation),"古い生成結果を破棄しました。");{Query q(db,"UPDATE operations SET phase=1 WHERE id=?");q.T(1,op);q.Step();}if(fault)fault("verified");p.Check();Need(Current(id,item.generation)&&config.mode!=2,"生成要求または容量設定が変更されました。");
 if(!fs::exists(target))Publish(temp,target);else{Need(Hash(target,p)==sha,"同一SHAの保存内容が一致しません。");DeleteFileW(temp.c_str());}if(fault)fault("published");
 Transaction tx(db);Query q(db,"INSERT OR IGNORE INTO assets VALUES(?,?,?)");q.T(1,sha);q.I(2,source.size);q.I(3,Now());q.Step();Bind(item,sha,revision);Query done(db,"DELETE FROM operations WHERE id=?");done.T(1,op);done.Step();tx.Commit();if(fault)fault("bound");return true;
}
Resolved Store::Resolve(const Item& requested,Progress& p){
 p.Check();std::lock_guard<std::recursive_mutex> l(mutex);Need(Current(requested.id,requested.generation),"表示要求が変更されました。");auto item=Get(requested.id);bool exists=false,unchanged=false;std::unique_ptr<ThumbnailSource> original;
 try{PlainAncestors(item.path);original=std::make_unique<ThumbnailSource>(item.path);exists=true;unchanged=MdbRevision(item.path)==item.revision;}catch(...){}
 if(ValidSha(item.sha)&&(!exists||unchanged)){
  auto file=cache/(item.sha+L".bin");if(fs::exists(file)){try{PlainAncestors(file);auto guard=std::make_unique<ThumbnailSource>(file.wstring());auto key=guard->key;if(verified[item.sha]!=key){Need(Hex(guard->Digest([&]{return !p.cancel;}))==item.sha,"キャッシュが破損しています。");verified[item.sha]=key;}auto pin=std::make_shared<Pin>();pin->store=shared_from_this();pin->sha=item.sha;pin->source=std::move(guard);++pins[item.sha];Query touch(db,"UPDATE assets SET used=? WHERE sha=?");touch.I(1,Now());touch.T(2,item.sha);touch.Step();return {file,exists?L"キャッシュ表示中":L"参照切れ・キャッシュ表示中",pin,true};}catch(...){p.Check();if(!exists)throw;}}
 }
 Need(exists,"参照切れ・画像なし（復元／指定を確認してください）。");auto pin=std::make_shared<Pin>();pin->source=std::move(original);return {item.path,unchanged?L"原画像表示":L"原画像更新・現在の画像を表示",pin,false};
}
void Store::Collect(const std::wstring& sha){if(!ValidSha(sha))return;std::lock_guard<std::recursive_mutex> l(mutex);Query refs(db,"SELECT COUNT(*) FROM items WHERE sha=?");refs.T(1,sha);refs.Step();if(refs.I(0)){eraseWhenIdle.erase(sha);return;}if(pins.count(sha)){eraseWhenIdle.insert(sha);return;}auto file=cache/(sha+L".bin");if(fs::exists(file)&&(!Plain(file)||!DeleteFileW(file.c_str()))){eraseWhenIdle.insert(sha);return;}Query remove(db,"DELETE FROM assets WHERE sha=?");remove.T(1,sha);remove.Step();verified.erase(sha);eraseWhenIdle.erase(sha);}
void Store::DropCache(Id id){std::lock_guard<std::recursive_mutex> l(mutex);auto item=Get(id);{Transaction tx(db);Query clear(db,"UPDATE items SET sha='',generation=generation+1 WHERE id=?");clear.I(1,id);clear.Step();tx.Commit();}Collect(item.sha);}
void Store::Restore(Id id,const fs::path& destination,Progress& p){
 auto item=Get(id);Need(ValidSha(item.sha),"復元できるキャッシュがありません。");auto input=Resolve(item,p);Need(input.cached,"復元には保存済みキャッシュが必要です。");PlainAncestors(destination.parent_path());Need(!fs::exists(destination)&&ImageExtension(destination),"復元先は新規PNG／JPEG／WebP名を指定してください。");auto op=Unique();auto temp=destination.parent_path()/(L".kpe-"+op+L".tmp");
 {std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"INSERT INTO operations VALUES(?,1,?,?,?,?,?,0)");q.T(1,op);q.I(2,id);q.I(3,item.generation);q.T(4,temp.wstring());q.T(5,destination.wstring());q.T(6,item.sha);q.Step();}
 if(fault)fault("restore-prepared");Need(CopyVerified(input.path,temp,p,[&]{return Current(id,item.generation);})==item.sha,"復元内容が一致しません。");p.Check();{std::lock_guard<std::recursive_mutex> l(mutex);Need(Current(id,item.generation),"復元要求が変更されました。");Query q(db,"UPDATE operations SET phase=1 WHERE id=?");q.T(1,op);q.Step();Publish(temp,destination);}if(fault)fault("restore-published");
 auto revision=MdbRevision(destination.wstring());Need(Hash(destination,p)==item.sha,"復元後の画像が一致しません。");{std::lock_guard<std::recursive_mutex> l(mutex);Transaction tx(db);Need(Current(id,item.generation),"復元中に参照先が変更されました。");Query q(db,"UPDATE items SET path=?,revision=?,generation=generation+1 WHERE id=?");q.T(1,fs::absolute(destination).wstring());q.T(2,revision);q.I(3,id);q.Step();Query done(db,"DELETE FROM operations WHERE id=?");done.T(1,op);done.Step();tx.Commit();}if(fault)fault("restore-bound");input.hold.reset();DropCache(id);
}
std::vector<Item> Store::Broken(){std::vector<Item> all;{std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,(std::string("SELECT ")+ItemColumns+" FROM items WHERE sha<>''").c_str());while(q.Step()==SQLITE_ROW)all.push_back(Row(q));}std::vector<Item> broken;for(auto& i:all)try{PlainAncestors(i.path);ThumbnailSource source(i.path);}catch(...){broken.push_back(i);}return broken;}
void Store::Recover(Progress* shared){
 struct Op{std::wstring id,source,target,sha;Id kind,item,generation,phase;};std::vector<Op> ops;{Query q(db,"SELECT id,kind,item,generation,source,target,sha,phase FROM operations");while(q.Step()==SQLITE_ROW)ops.push_back({q.T(0),q.T(4),q.T(5),q.T(6),q.I(1),q.I(2),q.I(3),q.I(7)});}
 for(auto& op:ops)try{Progress local;auto& p=shared?*shared:local;p.Check();if(op.kind==2){if(!ValidSha(op.sha)||op.phase<1)continue;fs::path where=fs::exists(op.target)?fs::path(op.target):fs::path(op.source);if(fs::is_directory(where)&&Plain(where))RecoverImportFolder(*this,where,fs::path(op.target),op.sha,op.id,p);continue;}if(!ValidSha(op.sha)||!Current(op.item,op.generation))continue;auto item=Get(op.item);
  if(op.kind==0){auto temp=stage/(op.id+L".tmp"),target=cache/(op.sha+L".bin");if(op.target!=target.wstring())continue;
   if(!fs::exists(target)&&op.phase>=1&&fs::exists(temp)&&Hash(temp,p)==op.sha)Publish(temp,target);
   if(fs::exists(target)&&Hash(target,p)==op.sha&&(!fs::exists(item.path)||Hash(item.path,p)==op.sha)){Transaction tx(db);Query q(db,"INSERT OR IGNORE INTO assets VALUES(?,?,?)");q.T(1,op.sha);q.I(2,fs::file_size(target));q.I(3,Now());q.Step();Bind(item,op.sha,fs::exists(item.path)?MdbRevision(item.path):item.revision);Query done(db,"DELETE FROM operations WHERE id=?");done.T(1,op.id);done.Step();tx.Commit();}
  }else if(op.kind==1&&op.phase>=1&&fs::exists(op.target)&&Hash(op.target,p)==op.sha){Transaction tx(db);Query q(db,"UPDATE items SET path=?,revision=?,generation=generation+1 WHERE id=?");q.T(1,op.target);q.T(2,MdbRevision(op.target));q.I(3,op.item);q.Step();Query done(db,"DELETE FROM operations WHERE id=?");done.T(1,op.id);done.Step();tx.Commit();}
 }catch(...){} // Ambiguous operations and their files are deliberately retained.
}
Id Store::Import(const std::wstring& name,Playback settings,const std::vector<ImportedItem>& files,Progress& p,const std::wstring& operation){std::lock_guard<std::recursive_mutex> l(mutex);Need(files.size()<=1000,"リストは1,000件までです。");Transaction tx(db);auto id=Create(name,settings);Id position=0;for(auto& f:files){p.Check();Query q(db,"INSERT INTO items(list_id,position,registered,generation,path,revision,sha,date) VALUES(?,?,?,1,?,?,'',?)");q.I(1,id);q.I(2,++position);q.I(3,f.registered);q.T(4,f.path);q.T(5,MdbRevision(f.path));q.T(6,f.date);q.Step();}if(!operation.empty()){Query done(db,"DELETE FROM operations WHERE id=? AND kind=2");done.T(1,operation);done.Step();}tx.Commit();return id;}
std::wstring Store::RecordImport(const fs::path& from,const fs::path& to,const std::wstring& sha){std::lock_guard<std::recursive_mutex> l(mutex);Need(ValidSha(sha),"復旧定義のSHAが不正です。");auto id=Unique();Query q(db,"INSERT INTO operations VALUES(?,2,0,0,?,?,?,0)");q.T(1,id);q.T(2,from.wstring());q.T(3,to.wstring());q.T(4,sha);q.Step();return id;}
void Store::ReadyOperation(const std::wstring& id){std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"UPDATE operations SET phase=1 WHERE id=? AND kind=2");q.T(1,id);q.Step();}
void Store::ForgetOperation(const std::wstring& id){std::lock_guard<std::recursive_mutex> l(mutex);Query q(db,"DELETE FROM operations WHERE id=?");q.T(1,id);q.Step();}
std::vector<std::wstring> Store::PendingOperations(){std::lock_guard<std::recursive_mutex> l(mutex);std::vector<std::wstring> out;Query q(db,"SELECT id,kind,phase,target FROM operations ORDER BY id");while(q.Step()==SQLITE_ROW)out.push_back(q.T(0)+L" / 種類 "+std::to_wstring(q.I(1))+L" / 段階 "+std::to_wstring(q.I(2))+L" / "+q.T(3));return out;}
void Store::RetryRecovery(Progress* p){std::lock_guard<std::recursive_mutex> l(mutex);Recover(p);if(p)p->Check();}

}
