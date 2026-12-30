#include "ViewerRuntime.h"
#include "CacheExchange.h"
#include "FileIo.h"
#include "ZipCrc32.h"
#include "ImageDecode.h"
#include "Performance.h"
#include <winsqlite/winsqlite3.h>
#include <array>
#include <cstring>
#include <set>
namespace {
constexpr int Magic=0x4b504543;
constexpr uint64_t MaxPack=64ull*1024*1024*1024,MaxEntries=100000;
constexpr size_t MaxText=2*1024*1024;
void Require(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
struct StorageError:std::runtime_error{using std::runtime_error::runtime_error;};
void SqlCheck(int rc){if(rc==SQLITE_FULL)throw StorageError("作業用の空き容量またはパック上限が不足しています。");if(rc!=SQLITE_OK&&rc!=SQLITE_ROW&&rc!=SQLITE_DONE)throw std::runtime_error("パックを読み書きできません。形式・容量・保存先をご確認ください。コード: "+std::to_string(rc));}
struct Db {
    sqlite3* p=nullptr;fs::path file;
    Db(const fs::path& path,bool readOnly,CacheExchangeProgress* progress=nullptr):file(path){
        int rc=sqlite3_open_v2(winrt::to_string(path.wstring()).c_str(),&p,readOnly?SQLITE_OPEN_READONLY:SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE,nullptr);
        if(rc!=SQLITE_OK){if(p)sqlite3_close(p);p=nullptr;SqlCheck(rc);}
        sqlite3_busy_timeout(p,100);sqlite3_limit(p,SQLITE_LIMIT_LENGTH,16*1024*1024);sqlite3_limit(p,SQLITE_LIMIT_ATTACHED,0);
        sqlite3_exec(p,"PRAGMA cache_size=-4096; PRAGMA trusted_schema=OFF;",nullptr,nullptr,nullptr);
        if(progress)sqlite3_progress_handler(p,1000,[](void* ctx){return static_cast<CacheExchangeProgress*>(ctx)->cancel.load()?1:0;},progress);
    }
    ~Db(){if(p)sqlite3_close_v2(p);}
    void Sql(const std::string& sql){SqlCheck(sqlite3_exec(p,sql.c_str(),nullptr,nullptr,nullptr));}
};
struct Query{
    sqlite3_stmt* p=nullptr;
    Query(Db& db,const char* sql){SqlCheck(sqlite3_prepare_v2(db.p,sql,-1,&p,nullptr));}
    ~Query(){sqlite3_finalize(p);}
    void S(int n,const std::wstring& s){Require(s.size()<=MaxText,"Cache text is too large");for(size_t i=0;i<s.size();++i){if(s[i]>=0xd800&&s[i]<=0xdbff){Require(++i<s.size()&&s[i]>=0xdc00&&s[i]<=0xdfff,"Invalid Unicode");}else Require(s[i]<0xdc00||s[i]>0xdfff,"Invalid Unicode");}SqlCheck(sqlite3_bind_text16(p,n,s.data(),int(s.size()*2),SQLITE_TRANSIENT));}
    void I(int n,int64_t value){SqlCheck(sqlite3_bind_int64(p,n,value));}
    void B(int n,const void* value,size_t size){Require(size<=16*1024*1024,"Cache field is too large");SqlCheck(sqlite3_bind_blob(p,n,value,int(size),SQLITE_TRANSIENT));}
    int Step(){auto rc=sqlite3_step(p);SqlCheck(rc);return rc;}
    int64_t I(int n){Require(sqlite3_column_type(p,n)==SQLITE_INTEGER,"Invalid cache number");return sqlite3_column_int64(p,n);}
    std::wstring S(int n){Require(sqlite3_column_type(p,n)==SQLITE_TEXT,"Invalid cache text");int size=sqlite3_column_bytes16(p,n);Require(size>=0&&size%2==0&&size/2<=MaxText,"Invalid cache text size");auto value=static_cast<const wchar_t*>(sqlite3_column_text16(p,n));return value?std::wstring(value,size/2):L"";}
    std::vector<BYTE> B(int n){Require(sqlite3_column_type(p,n)==SQLITE_BLOB,"Invalid cache bytes");int size=sqlite3_column_bytes(p,n);Require(size>=0&&size<=16*1024*1024,"Invalid cache byte size");auto value=static_cast<const BYTE*>(sqlite3_column_blob(p,n));return size?std::vector<BYTE>(value,value+size):std::vector<BYTE>{};}
    bool Null(int n){return sqlite3_column_type(p,n)==SQLITE_NULL;}
};
int64_t Number(Db& db,const char* sql){Query q(db,sql);Require(q.Step()==SQLITE_ROW,"Missing package value");return q.I(0);}
void Space(const fs::path& folder,uint64_t extra){std::error_code ec;auto available=fs::space(folder,ec).available;if(ec||available<64ull*1024*1024||extra>available-64ull*1024*1024)throw StorageError("作業または保存先の空き容量が不足しています（64MiBの余裕を確保します）。");}
bool Plain(const fs::path& path){auto a=GetFileAttributesW(path.c_str());return a!=INVALID_FILE_ATTRIBUTES&&!(a&FILE_ATTRIBUTE_REPARSE_POINT);}
std::wstring Lower(std::wstring value){if(!value.empty())CharLowerBuffW(value.data(),DWORD(value.size()));return value;}
std::wstring Relative(const fs::path& root,const std::wstring& source){
    auto base=NormalizeFolderAddress(root.wstring());if(base.back()!=L'\\')base+=L'\\';auto path=fs::absolute(source).lexically_normal().wstring();
    if(Lower(path).compare(0,base.size(),Lower(base))!=0)return L"";return path.substr(base.size());
}
bool ValidRelative(const std::wstring& text){
    if(text.empty()||text.size()>32700||text.find(L"\\\\")!=text.npos||text.find_first_of(L"/:<>\"|?*")!=text.npos||text.front()==L'\\'||text.back()==L'\\')return false;
    for(auto c:text)if(c<32)return false;
    for(auto& item:fs::path(text)){auto part=item.wstring();if(part.empty()||part==L"."||part==L".."||part.back()==L'.'||part.back()==L' ')return false;auto stem=Lower(fs::path(part).stem().wstring());if(stem==L"con"||stem==L"prn"||stem==L"nul"||stem==L"aux"||(stem.size()==4&&(stem.substr(0,3)==L"com"||stem.substr(0,3)==L"lpt")&&stem[3]>=L'1'&&stem[3]<=L'9'))return false;}
    auto ext=Lower(fs::path(text).extension().wstring());return ext==L".png"||ext==L".jpg"||ext==L".jpeg"||ext==L".webp";
}
bool Backup(const std::wstring& path){return Lower(fs::path(path).filename().wstring()).find(L"ab_")!=std::wstring::npos;}
void Root(const fs::path& root){Require(fs::is_directory(root)&&Plain(root),"写真フォルダーを使用できません。場所・アクセス権を確認してください。");auto part=root.root_path();for(auto& item:root.relative_path()){part/=item;Require(Plain(part),"写真フォルダーのリンク・再解析ポイントは対象外です。");}}
bool PhotoPath(const fs::path& root,const std::wstring& relative,fs::path* actual=nullptr){
    auto path=root;
    for(auto& item:fs::path(relative)){
        WIN32_FIND_DATAW info{};auto found=FindFirstFileW((path/item).c_str(),&info);if(found==INVALID_HANDLE_VALUE)return false;FindClose(found);
        Require(!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT),"写真のリンク・再解析ポイントは対象外です。");path/=info.cFileName;
    }
    if(!fs::is_regular_file(path))return false;if(actual)*actual=path;return true;
}
std::wstring Hex(const SourceDigest& digest){std::wstring text;for(auto b:digest){text+=L"0123456789abcdef"[b>>4];text+=L"0123456789abcdef"[b&15];}return text;}
SourceDigest Digest(const std::wstring& text){Require(text.size()==64&&text.find_first_not_of(L"0123456789abcdef")==text.npos,"Invalid source digest");SourceDigest value{};for(int i=0;i<32;++i)value[i]=BYTE(std::stoul(text.substr(i*2,2),nullptr,16));return value;}
std::wstring Terms(const MdbRecord& row){JsonArray terms;for(auto& term:row.terms){JsonObject value;value.Insert(L"a",JsonValue::CreateNumberValue(term.axis));value.Insert(L"v",JsonValue::CreateStringValue(term.value));value.Insert(L"l",JsonValue::CreateStringValue(term.label));value.Insert(L"r",JsonValue::CreateNumberValue(term.roles));terms.Append(value);}return std::wstring(terms.Stringify());}
void DecodeTerms(const std::wstring& text,MdbRecord& row){
    auto terms=JsonArray::Parse(text);Require(terms.Size()<=10000,"Too many metadata terms");std::set<std::tuple<int,std::wstring,std::wstring>> unique;
    for(auto item:terms){auto o=item.GetObject();double axis=o.GetNamedNumber(L"a"),roles=o.GetNamedNumber(L"r");Require(axis>=0&&axis<=6&&floor(axis)==axis&&roles>=0&&roles<=7&&floor(roles)==roles,"Invalid metadata term");MdbTerm term{int(axis),std::wstring(o.GetNamedString(L"v")),std::wstring(o.GetNamedString(L"l")),int(roles)};Require(!term.value.empty()&&term.value.size()<=65536&&term.label.size()<=65536&&unique.emplace(term.axis,term.value,term.label).second,"Invalid or duplicate metadata term");row.terms.push_back(std::move(term));}
}
SourceDigest MetadataHash(const SourceDigest& source,const std::wstring& body,const std::wstring& terms,bool people,int64_t dateOffset){
    Require(body.size()<=MaxText&&terms.size()<=MaxText,"Metadata is too large");
    std::vector<BYTE> bytes(source.begin(),source.end());
    for(auto& text:{body,terms}){uint64_t size=text.size();auto b=reinterpret_cast<const BYTE*>(&size);bytes.insert(bytes.end(),b,b+sizeof(size));auto p=reinterpret_cast<const BYTE*>(text.data());bytes.insert(bytes.end(),p,p+text.size()*2);}auto offset=reinterpret_cast<const BYTE*>(&dateOffset);bytes.insert(bytes.end(),offset,offset+sizeof(dateOffset));bytes.push_back(people?1:0);return ThumbnailDigest(bytes.data(),bytes.size());
}
struct Hasher{
    BCRYPT_HASH_HANDLE hash=nullptr;
    Hasher(){Require(BCryptCreateHash(ThumbnailHashProvider(),&hash,nullptr,0,nullptr,0,0)>=0,"Hash unavailable");}
    ~Hasher(){if(hash)BCryptDestroyHash(hash);}
    void Bytes(const void* bytes,size_t size){Require(size<=MAXDWORD&&BCryptHashData(hash,const_cast<BYTE*>(static_cast<const BYTE*>(bytes)),ULONG(size),0)>=0,"Hash failed");}
    void Text(const std::wstring& text){uint64_t size=text.size();Bytes(&size,sizeof(size));Bytes(text.data(),text.size()*2);}
    SourceDigest Finish(){SourceDigest result{};Require(BCryptFinishHash(hash,result.data(),32,0)>=0,"Hash failed");return result;}
};
SourceDigest PixelHash(const SourceDigest& source,const Pixels& pixels){Hasher hash;hash.Bytes(source.data(),32);hash.Bytes(&pixels.width,sizeof(pixels.width));hash.Bytes(&pixels.height,sizeof(pixels.height));hash.Bytes(pixels.data.data(),pixels.data.size());return hash.Finish();}
SourceDigest NameHash(const IdNameTable& names){Hasher hash;for(auto& pair:names){hash.Text(pair.first);hash.Text(pair.second);}return hash.Finish();}
SourceDigest PathHash(Db& db){Hasher hash;Query q(db,"SELECT relative,sha FROM paths ORDER BY relative");while(q.Step()==SQLITE_ROW){hash.Text(q.S(0));hash.Text(q.S(1));}return hash.Finish();}
void Manifest(Db& db,const IdNameTable& names,bool verify){
    auto nameHash=NameHash(names),pathHash=PathHash(db);
    for(auto& pair:{std::make_pair(L"names-sha256",nameHash),std::make_pair(L"paths-sha256",pathHash)}){
        if(verify){Query q(db,"SELECT value FROM manifest WHERE key=?");q.S(1,pair.first);Require(q.Step()==SQLITE_ROW,"Missing manifest hash");auto bytes=q.B(0);Require(bytes.size()==32&&std::equal(bytes.begin(),bytes.end(),pair.second.begin()),"パックの対応表・写真対応の整合性確認に失敗しました。");}
        else{Query q(db,"INSERT INTO manifest VALUES(?,?)");q.S(1,pair.first);q.B(2,pair.second.data(),32);q.Step();}
    }
}
struct HeldFile {
    winrt::file_handle handle;

    HeldFile(const fs::path& path, DWORD access, DWORD creation)
        : handle(CreateFileW(path.c_str(), access, FILE_SHARE_READ, nullptr, creation,
            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr)) {
        if (!handle) winrt::throw_last_error();
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(handle.get(), &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
            throw std::runtime_error("Cache package is not a plain file");
    }

    uint64_t Size() {
        LARGE_INTEGER size{};
        winrt::check_bool(GetFileSizeEx(handle.get(), &size));
        Require(size.QuadPart >= 0 && uint64_t(size.QuadPart) <= MaxPack, "パックが64GiBの上限を超えています。");
        return size.QuadPart;
    }
    void Read(void* bytes, DWORD count) {
        const auto status = file_io::ReadExact(handle.get(), bytes, count);
        if (status == file_io::TransferStatus::Failed) winrt::throw_last_error();
        Require(status == file_io::TransferStatus::Complete, "Truncated package");
    }
    void Write(const void* bytes, DWORD count) {
        const auto status = file_io::WriteExact(handle.get(), bytes, count);
        if (status == file_io::TransferStatus::Failed) winrt::throw_last_error();
        Require(status == file_io::TransferStatus::Complete, "Incomplete package write");
    }
    void Seek(uint64_t offset) {
        LARGE_INTEGER value{};
        value.QuadPart = offset;
        winrt::check_bool(SetFilePointerEx(handle.get(), value, nullptr, FILE_BEGIN));
    }
    void Flush() { winrt::check_bool(FlushFileBuffers(handle.get())); }
};
std::wstring Unique(){GUID guid{};winrt::check_hresult(CoCreateGuid(&guid));wchar_t value[40]{};StringFromGUID2(guid,value,40);return value;}
struct Workspace{
    fs::path root;
    explicit Workspace(const fs::path& parent){Require(!parent.empty()&&fs::is_directory(parent)&&Plain(parent),"作業フォルダーを使用できません。");root=parent/Unique();Require(CreateDirectoryW(root.c_str(),nullptr)!=FALSE,"作業フォルダーを作成できません。");}
    ~Workspace(){for(auto name:{L"pack.sqlite",L"pack.sqlite-journal",L"snapshot.sqlite",L"snapshot.sqlite-journal",L"unpacked.sqlite"}){auto p=root/name;std::error_code ec;if(Plain(root)&&Plain(p)&&fs::is_regular_file(p,ec))fs::remove(p,ec);}std::error_code ec;if(Plain(root))fs::remove(root,ec);}
};
void Put16(std::vector<BYTE>& b,uint16_t n){b.push_back(BYTE(n));b.push_back(BYTE(n>>8));}
void Put32(std::vector<BYTE>& b,uint32_t n){Put16(b,uint16_t(n));Put16(b,uint16_t(n>>16));}
uint16_t U16(const std::vector<BYTE>& b,size_t n){return uint16_t(b.at(n))|uint16_t(b.at(n+1))<<8;}
uint32_t U32(const std::vector<BYTE>& b,size_t n){return uint32_t(U16(b,n))|uint32_t(U16(b,n+2))<<16;}
uint32_t Transfer(HeldFile& in,HeldFile* out,uint64_t size,CacheExchangeProgress& p){std::vector<BYTE> bytes(1024*1024);uint32_t crc=~0u;while(size){p.Check();auto n=DWORD(std::min<uint64_t>(size,bytes.size()));in.Read(bytes.data(),n);if(out)out->Write(bytes.data(),n);crc=UpdateZipCrc32(crc,bytes.data(),n);size-=n;++p.done;}return ~crc;}
void Zip(const fs::path& database,const fs::path& target,CacheExchangeProgress& p){
    HeldFile input(database,GENERIC_READ,OPEN_EXISTING);auto size=input.Size();Require(size<0xffffffffull-256,"ZIPの上限は4GiB未満です。KPECACHE形式、または狭い範囲で書き出してください。");
    Space(target.parent_path(),size+122);
    p.Phase(L"ZIPを作成しています",(size+1048575)/1048576*2);auto crc=Transfer(input,nullptr,size,p);input.Seek(0);
    HeldFile out(target,GENERIC_READ|GENERIC_WRITE,CREATE_NEW);std::string name="cache.sqlite";std::vector<BYTE> b;
    Put32(b,0x04034b50);Put16(b,20);Put16(b,0x0800);Put16(b,0);Put16(b,0);Put16(b,0x21);Put32(b,crc);Put32(b,uint32_t(size));Put32(b,uint32_t(size));Put16(b,uint16_t(name.size()));Put16(b,0);b.insert(b.end(),name.begin(),name.end());out.Write(b.data(),DWORD(b.size()));
    Require(Transfer(input,&out,size,p)==crc,"Package changed during ZIP creation");uint32_t offset=uint32_t(b.size()+size);b.clear();
    Put32(b,0x02014b50);Put16(b,20);Put16(b,20);Put16(b,0x0800);Put16(b,0);Put16(b,0);Put16(b,0x21);Put32(b,crc);Put32(b,uint32_t(size));Put32(b,uint32_t(size));Put16(b,uint16_t(name.size()));Put16(b,0);Put16(b,0);Put16(b,0);Put16(b,0);Put32(b,0);Put32(b,0);b.insert(b.end(),name.begin(),name.end());auto directory=uint32_t(b.size());
    Put32(b,0x06054b50);Put16(b,0);Put16(b,0);Put16(b,1);Put16(b,1);Put32(b,directory);Put32(b,offset);Put16(b,0);out.Write(b.data(),DWORD(b.size()));out.Flush();
}
void Unzip(HeldFile& input,const fs::path& output,CacheExchangeProgress& p){
    auto size=input.Size();Require(size>=110&&size<0xffffffffull,"キャッシュZIPの構造を確認できません。本アプリの共有画面で書き出したパックを選択してください。");std::vector<BYTE> end(22);input.Seek(size-22);input.Read(end.data(),22);
    Require(U32(end,0)==0x06054b50&&U16(end,4)==0&&U16(end,6)==0&&U16(end,8)==1&&U16(end,10)==1&&U16(end,20)==0,"本アプリで作成したキャッシュZIPを指定してください。");
    auto count=U32(end,12),offset=U32(end,16);Require(count==58&&uint64_t(offset)+count==size-22,"キャッシュZIPの構造を確認できません。本アプリの共有画面で書き出したパックを選択してください。");std::vector<BYTE> cd(count);input.Seek(offset);input.Read(cd.data(),count);
    Require(U32(cd,0)==0x02014b50&&U16(cd,8)==0x0800&&U16(cd,10)==0&&U16(cd,28)==12&&U16(cd,30)==0&&U16(cd,32)==0&&U16(cd,34)==0&&U32(cd,38)==0&&U32(cd,42)==0&&std::string(cd.begin()+46,cd.end())=="cache.sqlite","未対応のZIP形式です。本アプリで作成したパックを使用してください。");
    uint32_t bytes=U32(cd,24),crc=U32(cd,16);Require(bytes==U32(cd,20)&&uint64_t(bytes)+42==offset,"キャッシュZIPの構造を確認できません。本アプリの共有画面で書き出したパックを選択してください。");
    std::vector<BYTE> local(42);input.Seek(0);input.Read(local.data(),42);
    Require(U32(local,0)==0x04034b50&&U16(local,6)==0x0800&&U16(local,8)==0&&U32(local,14)==crc&&U32(local,18)==bytes&&U32(local,22)==bytes&&U16(local,26)==12&&U16(local,28)==0&&std::string(local.begin()+30,local.end())=="cache.sqlite","キャッシュZIPの構造を確認できません。本アプリの共有画面で書き出したパックを選択してください。");
    Space(output.parent_path(),bytes);
    p.Phase(L"ZIPを検証しています",(uint64_t(bytes)+1048575)/1048576);HeldFile out(output,GENERIC_WRITE,CREATE_NEW);Require(Transfer(input,&out,bytes,p)==crc,"ZIPの整合性確認に失敗しました。再度書出し・転送してください。");out.Flush();
}
void Publish(const fs::path& source,const fs::path& target,CacheExchangeProgress& p,const std::function<void()>& beforeCommit){
    Require(!fs::exists(target),"書出し先が既に存在します。新しいファイル名を指定してください。");auto temporary=target;temporary+=L"."+Unique()+L".tmp";
    try{
        auto ext=Lower(target.extension().wstring());Require(ext==L".zip"||ext==L".kpecache","ZIPまたはKPECACHEの拡張子を指定してください。");
        if(ext==L".zip")Zip(source,temporary,p);
        else{HeldFile in(source,GENERIC_READ,OPEN_EXISTING);auto size=in.Size();Space(target.parent_path(),size);p.Phase(L"パックを保存しています",(size+1048575)/1048576);{HeldFile out(temporary,GENERIC_WRITE,CREATE_NEW);Transfer(in,&out,size,p);out.Flush();}ThumbnailSource first(source.wstring()),second(temporary.wstring());Require(first.Digest([&]{return !p.cancel;})==second.Digest([&]{return !p.cancel;}),"保存したパックの確認に失敗しました。");}
        p.Check();beforeCommit();Require(file_io::PublishNew(temporary,target)!=FALSE,"パックを保存できません。既存ファイルは保持しました。");
    }catch(...){DeleteFileW(temporary.c_str());throw;}
}
struct Asset{std::wstring sha,body,terms;uint64_t size=0;Pixels pixels;SourceDigest pixelHash{},metadataHash{};bool metadata=false,people=false;int64_t dateOffset=-1;};
void CheckAsset(const Asset& a){
    auto source=Digest(a.sha);Require(a.size<=1024ull*1024*1024*1024,"Invalid original size");
    if(a.pixels.width||a.pixels.height||!a.pixels.data.empty()){Require(a.pixels.width>0&&a.pixels.width<=256&&a.pixels.height>0&&a.pixels.height<=256&&a.pixels.data.size()==size_t(a.pixels.width)*a.pixels.height*4,"Invalid thumbnail");Require(PixelHash(source,a.pixels)==a.pixelHash,"サムネイルの整合性確認に失敗しました。");}
    Require(!a.pixels.data.empty()||a.metadata,"Empty cache asset");
    if(a.metadata){Require(a.dateOffset>0&&uint64_t(a.dateOffset)<a.body.size()&&a.body[size_t(a.dateOffset)-1]==L'\n'&&a.body.find(L'\n',size_t(a.dateOffset))!=a.body.npos,"Invalid metadata date position");Require(MetadataHash(source,a.body,a.terms,a.people,a.dateOffset)==a.metadataHash,"MDB情報の整合性確認に失敗しました。");MdbRecord row;DecodeTerms(a.terms,row);}
}
Asset ReadAsset(Query& q){image::Info cached;cached.width=cached.height=256;image::Request request;auto admission=perf::Acquire(&cached,request);Asset a;a.pixels.ram=admission->ram;a.sha=q.S(0);auto size=q.I(1);Require(size>=0,"Invalid source size");a.size=uint64_t(size);
    if(!q.Null(2)){auto width=q.I(2),height=q.I(3);Require(width>0&&width<=256&&height>0&&height<=256,"Invalid thumbnail size");a.pixels.width=UINT(width);a.pixels.height=UINT(height);a.pixels.data=q.B(4);auto hash=q.B(5);Require(hash.size()==32,"Invalid pixel hash");memcpy(a.pixelHash.data(),hash.data(),32);}
    else Require(q.Null(3)&&q.Null(4)&&q.Null(5),"Incomplete pixel fields");
    if(!q.Null(6)){a.metadata=true;a.dateOffset=q.I(10);a.body=q.S(6);a.terms=q.S(7);auto people=q.I(8);Require(people==0||people==1,"Invalid metadata profile");a.people=people!=0;auto hash=q.B(9);Require(hash.size()==32,"Invalid metadata hash");memcpy(a.metadataHash.data(),hash.data(),32);}
    else Require(q.Null(7)&&q.Null(8)&&q.Null(9)&&q.Null(10),"Incomplete metadata fields");
    CheckAsset(a);return a;
}
constexpr const char* Columns="sha,size,width,height,pixels,pixel_hash,body,terms,people,metadata_hash,date_offset";
void WriteAsset(Db& db,const Asset& a,const std::wstring& path,CacheExchangeProgress& p){
    Require(ValidRelative(path)&&!Backup(path),"Invalid photo path");CheckAsset(a);
    {Query prior(db,"SELECT sha FROM paths WHERE relative=?");prior.S(1,Lower(path));if(prior.Step()==SQLITE_ROW){if(prior.S(0)!=a.sha){++p.skipped;return;}}else Require(p.entries<MaxEntries,"パック上限の10万件に達しました。");}
    Space(db.file.parent_path(),uint64_t(a.pixels.data.size())+uint64_t(a.body.size()+a.terms.size()+path.size())*4+65536);
    bool added=false;db.Sql("SAVEPOINT cache_entry");try{
        {Query q(db,"INSERT OR IGNORE INTO assets(sha,size) VALUES(?,?)");q.S(1,a.sha);q.I(2,a.size);q.Step();}
        if(!a.pixels.data.empty()){Query q(db,"UPDATE assets SET width=?,height=?,pixels=?,pixel_hash=? WHERE sha=? AND pixels IS NULL");q.I(1,a.pixels.width);q.I(2,a.pixels.height);q.B(3,a.pixels.data.data(),a.pixels.data.size());q.B(4,a.pixelHash.data(),32);q.S(5,a.sha);q.Step();}
        if(a.metadata){Query q(db,"UPDATE assets SET body=?,terms=?,people=?,metadata_hash=?,date_offset=? WHERE sha=? AND body IS NULL");q.S(1,a.body);q.S(2,a.terms);q.I(3,a.people);q.B(4,a.metadataHash.data(),32);q.I(5,a.dateOffset);q.S(6,a.sha);q.Step();}
        {Query q(db,"INSERT OR IGNORE INTO paths VALUES(?,?)");q.S(1,Lower(path));q.S(2,a.sha);q.Step();added=sqlite3_changes(db.p)!=0;}
        db.Sql("RELEASE cache_entry");
    }catch(...){db.Sql("ROLLBACK TO cache_entry");db.Sql("RELEASE cache_entry");throw;}
    if(!a.pixels.data.empty())++p.disk;if(a.metadata)++p.mdb;if(added)++p.entries;
}
Pixels DecodePhoto(const std::wstring& path){
    image::Request r;r.path=path;r.width=256;r.height=256;return image::Load(r).pixels;
}
void Schema(Db& db){
    Require(Number(db,"PRAGMA application_id")==Magic&&Number(db,"PRAGMA user_version")==1,"未対応のキャッシュパック形式または版です。");
    for(auto table:{"assets","paths","names","manifest"}){Query q(db,"SELECT type FROM sqlite_master WHERE name=?");q.S(1,winrt::to_hstring(table).c_str());Require(q.Step()==SQLITE_ROW&&q.S(0)==L"table","Invalid cache package schema");}
    Query check(db,"PRAGMA quick_check(1)");Require(check.Step()==SQLITE_ROW&&check.S(0)==L"ok","キャッシュパックが破損しています。");
    Require(Number(db,"SELECT COUNT(*) FROM paths")<=MaxEntries&&Number(db,"SELECT COUNT(*) FROM assets")<=MaxEntries&&Number(db,"SELECT COUNT(*) FROM names")<=MaxEntries,"パックが10万件の項目上限を超えています。");
}
IdNameTable ReadNames(Db& db){IdNameTable names;Query q(db,"SELECT id,name FROM names ORDER BY id");while(q.Step()==SQLITE_ROW){auto id=q.S(0),name=q.S(1);Require(CanonicalDisplayId(id)==id&&ValidateDisplayName(name)==name&&!name.empty()&&names.emplace(id,name).second,"Invalid ID name entry");}SerializeIdNames(names);return names;}
}
void CacheExchangeProgress::Check()const{if(cancel)throw std::runtime_error("キャッシュ共有処理をキャンセルしました。");}
std::wstring CacheExchangeProgress::Summary()const{
    return L"画像対応: "+std::to_wstring(entries.load())+L"件\r\nディスク: "+std::to_wstring(disk.load())+L"件 / MDB: "+std::to_wstring(mdb.load())+L"件 / 対応表追加: "+std::to_wstring(names.load())+
        L"件\r\n既存保持: "+std::to_wstring(kept.load())+L"件 / 画像なし: "+std::to_wstring(missing.load())+L"件 / SHA不一致: "+std::to_wstring(mismatch.load())+
        L"件\r\n容量・設定・非対応による未保持: "+std::to_wstring(skipped.load())+L"件 / 読込み等の失敗: "+std::to_wstring(errors.load())+L"件";
}
void ExportCachePackage(const CacheExchangeOptions& options,DiskThumbnailCache& disk,MetadataDb& mdb,const IdNameTable& names,CacheExchangeProgress& p){
    perf::Context context(perf::Priority::Background,[&]{p.Check();});
    Require(options.disk||options.mdb||options.names,"書き出すキャッシュを選択してください。");auto root=fs::absolute(options.photos).lexically_normal();Root(root);auto destination=fs::absolute(options.package).lexically_normal();auto extension=Lower(destination.extension().wstring());Require(extension==L".zip"||extension==L".kpecache","ZIP または KPECACHEのファイル名を指定してください。");Require(!fs::exists(destination),"新しい書出し先のファイル名を指定してください。");
    const auto diskTicket=disk.Ticket();
    auto checkDisk=[&]{if(options.disk)disk.RequireInventory(diskTicket);};
    if(options.disk){
        if(disk.GetInventory(diskTicket)==DiskThumbnailCache::Inventory::Preparing)p.Phase(L"ディスクキャッシュを集計中…");
        disk.WaitForInventory(diskTicket,[&]{p.Check();});
    }
    Workspace work(options.work);auto file=work.root/L"pack.sqlite";
    {Db db(file,false,&p);db.Sql("PRAGMA page_size=4096; PRAGMA max_page_count=16777216; PRAGMA journal_mode=DELETE; PRAGMA synchronous=FULL; PRAGMA application_id="+std::to_string(Magic)+"; PRAGMA user_version=1; CREATE TABLE assets(sha TEXT PRIMARY KEY,size INTEGER NOT NULL,width INTEGER,height INTEGER,pixels BLOB,pixel_hash BLOB,body TEXT,terms TEXT,people INTEGER,metadata_hash BLOB,date_offset INTEGER); CREATE TABLE paths(relative TEXT PRIMARY KEY,sha TEXT NOT NULL); CREATE TABLE names(id TEXT PRIMARY KEY,name TEXT NOT NULL); CREATE TABLE manifest(key TEXT PRIMARY KEY,value BLOB NOT NULL);");
        db.Sql("BEGIN");
        if(options.disk){auto keys=disk.StoredKeys(diskTicket);keys.erase(std::remove_if(keys.begin(),keys.end(),[&](const auto& key){return Relative(root,key.substr(0,key.find(L'|'))).empty();}),keys.end());Require(keys.size()<=MaxEntries,"Too many cached thumbnails; choose a smaller scope");p.Phase(L"ディスクキャッシュを書き出しています",keys.size());
            for(auto& key:keys){p.Check();checkDisk();++p.done;auto separator=key.find(L'|');if(separator==key.npos)continue;auto path=key.substr(0,separator),relative=Relative(root,path);if(relative.empty()||!ValidRelative(relative)||Backup(path))continue;
                try{Asset asset;SourceDigest source{};bool known=false;if(!disk.ReadStored(key,asset.pixels,&known,&source,diskTicket)){++p.errors;continue;}
                    auto next=key.find(L'|',separator+1);Require(next!=key.npos,"Invalid cached key");asset.size=std::stoull(key.substr(separator+1,next-separator-1));
                    if(!known){if(!PhotoPath(root,relative)){++p.missing;continue;}ThumbnailSource original(path);source=original.Digest([&]{return !p.cancel;});asset.size=original.size;asset.pixels=DecodePhoto(path);Require(original.key==ThumbnailCache::Key(path),"Original changed during export");}
                    asset.sha=Hex(source);asset.pixelHash=PixelHash(source,asset.pixels);WriteAsset(db,asset,relative,p);
                }catch(const StorageError&){throw;}catch(...){p.Check();++p.errors;}
            }
        }
        if(options.mdb){p.Phase(L"MDBを準備しています");auto ticket=mdb.Ticket();mdb.ExportStored(work.root/L"snapshot.sqlite",[&](const MdbRecord& cached,const SourceDigest* known){
                p.Check();++p.done;auto relative=Relative(root,cached.path);if(relative.empty()||!ValidRelative(relative)||Backup(cached.path))return;
                try{MdbRecord row=cached;SourceDigest digest{};uint64_t size=0;
                    if(known){digest=*known;auto first=cached.revision.find(L'|'),next=cached.revision.find(L'|',first+1);Require(first!=std::wstring::npos&&next!=std::wstring::npos,"Invalid MDB revision");size=std::stoull(cached.revision.substr(first+1,next-first-1));}
                    else{if(!PhotoPath(root,relative)){++p.missing;return;}ThumbnailSource original(cached.path);digest=original.Digest([&]{return !p.cancel;});size=original.size;row=ReadMdbSource(cached.path);Require(original.key==ThumbnailCache::Key(cached.path),"Original changed during metadata export");if(row.backup||row.failed){++p.skipped;return;}mdb.RememberContent(row,digest,ticket);}
                    Asset asset;asset.sha=Hex(digest);asset.size=size;asset.metadata=true;asset.people=row.peopleReady;asset.body=row.text;asset.dateOffset=row.dateOffset;asset.terms=Terms(row);asset.metadataHash=MetadataHash(digest,asset.body,asset.terms,asset.people,asset.dateOffset);WriteAsset(db,asset,relative,p);
                }catch(const StorageError&){throw;}catch(...){p.Check();++p.errors;}
            },[&]{return !p.cancel;});
        }
        if(options.names){p.Phase(L"ID・表示名を書き出しています",names.size());auto normalized=ParseIdNames(SerializeIdNames(names)).names;for(auto& pair:normalized){p.Check();Query q(db,"INSERT INTO names VALUES(?,?)");q.S(1,pair.first);q.S(2,pair.second);q.Step();++p.names;++p.done;}}
        Require(p.entries||p.names,"選択範囲に書き出せるキャッシュがありません。");Require(p.entries<=MaxEntries,"Too many entries in cache package");p.Check();Manifest(db,ReadNames(db),false);db.Sql("COMMIT");Schema(db);
    }
    checkDisk();
    Publish(file,destination,p,checkDisk);
}
void ImportCachePackage(const CacheExchangeOptions& options,DiskThumbnailCache& disk,MetadataDb& mdb,IdNameStore* names,CacheExchangeProgress& p,bool preview){
    perf::Context context(perf::Priority::Background,[&]{p.Check();});
    const auto diskTicket=disk.Ticket();
    const bool writesDisk=options.disk&&!preview;
    auto checkDisk=[&]{if(writesDisk)disk.RequireInventory(diskTicket);};
    Require(options.disk||options.mdb||options.names,"取り込むキャッシュを選択してください。");auto root=fs::absolute(options.photos).lexically_normal();Root(root);Workspace work(options.work);
    HeldFile package(options.package,GENERIC_READ,OPEN_EXISTING);package.Size();auto ext=Lower(options.package.extension().wstring());Require(ext==L".zip"||ext==L".kpecache","本アプリのZIPまたはKPECACHEを指定してください。");
    auto path=options.package;if(ext==L".zip"){path=work.root/L"unpacked.sqlite";Unzip(package,path,p);}
    Db db(path,true,&p);Schema(db);auto idnames=ReadNames(db);Manifest(db,idnames,true);
    p.Phase(L"パック全体を検証しています",uint64_t(Number(db,"SELECT COUNT(*) FROM assets")));
    {Query q(db,(std::string("SELECT ")+Columns+" FROM assets").c_str());std::set<std::wstring> seen;while(q.Step()==SQLITE_ROW){p.Check();auto asset=ReadAsset(q);Require(seen.insert(asset.sha).second,"Duplicate cache content");++p.done;}}
    {Query q(db,"SELECT relative,sha FROM paths");std::set<std::wstring> seen;while(q.Step()==SQLITE_ROW){p.Check();auto relative=q.S(0),sha=q.S(1);Require(ValidRelative(relative)&&!Backup(relative)&&seen.insert(Lower(relative)).second,"Invalid or duplicate photo mapping");Digest(sha);Query find(db,"SELECT 1 FROM assets WHERE sha=?");find.S(1,sha);Require(find.Step()==SQLITE_ROW,"Missing cache content");}}
    if(writesDisk){
        if(disk.GetInventory(diskTicket)==DiskThumbnailCache::Inventory::Preparing)p.Phase(L"ディスクキャッシュを集計中…");
        disk.WaitForInventory(diskTicket,[&]{p.Check();});
    }
    auto mdbTicket=mdb.Ticket();p.Phase(L"原画像と照合して取り込んでいます",uint64_t(Number(db,"SELECT COUNT(*) FROM paths")));
    std::map<std::pair<std::wstring,uint64_t>,std::vector<fs::path>> byName;bool indexed=false;std::set<std::wstring> handled;
    auto candidates=[&](const std::wstring& relative,uint64_t size){
        if(!indexed){
            p.Phase(L"選択フォルダー内の同名候補を探しています");uint64_t count=0;
            for(fs::recursive_directory_iterator it(root,fs::directory_options::skip_permission_denied),end;it!=end;++it){
                p.Check();auto attributes=GetFileAttributesW(it->path().c_str());
                if(attributes==INVALID_FILE_ATTRIBUTES)continue;
                if(attributes&FILE_ATTRIBUTE_REPARSE_POINT){it.disable_recursion_pending();continue;}
                if(attributes&FILE_ATTRIBUTE_DIRECTORY)continue;
                auto name=it->path().filename().wstring(),rel=Relative(root,it->path().wstring());
                if(!ValidRelative(rel)||Backup(name))continue;Require(++count<=MaxEntries,"同名検索の画像が10万件を超えました。写真フォルダーを絞ってください。");
                std::error_code error;auto bytes=it->file_size(error);if(!error)byName[{Lower(name),bytes}].push_back(it->path());++p.done;
            }
            indexed=true;p.Phase(L"同名候補をSHAで照合しています");
        }
        auto found=byName.find({Lower(fs::path(relative).filename().wstring()),size});
        return found==byName.end()?std::vector<fs::path>{}:found->second;
    };
    Query paths(db,"SELECT relative,sha FROM paths ORDER BY relative");
    while(paths.Step()==SQLITE_ROW){
        p.Check();checkDisk();++p.done;auto relative=paths.S(0),sha=paths.S(1);
        Query q(db,(std::string("SELECT ")+Columns+" FROM assets WHERE sha=?").c_str());q.S(1,sha);Require(q.Step()==SQLITE_ROW,"Missing asset");auto asset=ReadAsset(q);
        fs::path actualPath;std::vector<fs::path> targets;
        if(PhotoPath(root,relative,&actualPath))targets.push_back(actualPath);
        else if(options.findByName)targets=candidates(relative,asset.size);
        if(targets.empty()){++p.missing;continue;}bool matched=false,different=false;
        for(auto& target:targets)try{
            p.Check();auto rel=Relative(root,target.wstring());if(!PhotoPath(root,rel,&actualPath))continue;
            auto sourcePath=actualPath.wstring();ThumbnailSource source(sourcePath);
            if(source.size!=asset.size||Hex(source.Digest([&]{return !p.cancel;}))!=sha){different=true;continue;}
            matched=true;auto digest=Digest(sha);
            if(!handled.insert(source.key+L"|"+sha).second){if(options.disk&&!asset.pixels.data.empty())++p.kept;if(options.mdb&&asset.metadata)++p.kept;continue;}
            ++p.entries;p.Check();checkDisk();
            if(preview){if(options.disk&&!asset.pixels.data.empty())++p.disk;if(options.mdb&&asset.metadata)++p.mdb;continue;}
            if(options.disk&&!asset.pixels.data.empty()){bool kept=false;if(disk.Import(source.key+L"|256x256|v2",sourcePath,asset.pixels,digest,diskTicket,kept)){if(kept)++p.kept;else ++p.disk;}else ++p.skipped;}
            if(options.mdb&&asset.metadata){MdbRecord row;row.path=sourcePath;row.revision=MdbRevision(sourcePath);row.text=asset.body;row.dateOffset=asset.dateOffset;auto end=row.text.find(L'\n',size_t(row.dateOffset));auto date=row.text.substr(size_t(row.dateOffset),end-size_t(row.dateOffset));if(date.size()<5||date.substr(date.size()-5)!=L"（XMP）")row.text.replace(size_t(row.dateOffset),end-size_t(row.dateOffset),PhotoFallbackDate(sourcePath));row.peopleReady=asset.people;DecodeTerms(asset.terms,row);bool kept=false;if(mdb.Import(row,digest,mdbTicket,kept)){if(kept)++p.kept;else ++p.mdb;}else ++p.skipped;}
        }catch(...){p.Check();checkDisk();++p.errors;}
        if(!matched&&different)++p.mismatch;
    }
    checkDisk();
    if(options.names&&!idnames.empty()){p.Check();Require(names!=nullptr,"ID・表示名の保存先を使用できません。");auto before=names->Snapshot(),merged=before;auto result=MergeIdNames(merged,{idnames,0});if(!preview)names->Save(merged,&before);p.names+=result.added;p.kept+=result.kept;}
}
