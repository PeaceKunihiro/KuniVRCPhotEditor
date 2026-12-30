#pragma once
#include "ViewerRuntime.h"
#include "MyList.h"
#include "ThumbnailSource.h"
#include "FileIo.h"
#include <winsqlite/winsqlite3.h>
#include <set>
#include <cstring>
#pragma comment(lib,"winsqlite3.lib")
namespace mylist {
std::shared_ptr<Reservation> ReserveDecode(const fs::path&,UINT,UINT,Progress&,bool essential=true);
void RecoverImportFolder(Store&,const std::filesystem::path&,const std::filesystem::path&,const std::wstring&,const std::wstring&,Progress&);
constexpr uint64_t GiB=1024ull*1024*1024,MiB=1024ull*1024,MaxImage=256*MiB,MaxPackage=10*GiB,MaxManifest=4*MiB;
inline void Need(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
inline void SqlCheck(int rc){Need(rc==SQLITE_OK||rc==SQLITE_ROW||rc==SQLITE_DONE,"マイリストDBを読み書きできません。使用中・容量・破損を確認してください。");}
inline void Sql(sqlite3* db,const char* sql){SqlCheck(sqlite3_exec(db,sql,nullptr,nullptr,nullptr));}
struct Query {
 sqlite3_stmt* p=nullptr;
 Query(sqlite3* db,const char* sql){SqlCheck(sqlite3_prepare_v2(db,sql,-1,&p,nullptr));}~Query(){sqlite3_finalize(p);}
 void T(int n,const std::wstring& s){SqlCheck(sqlite3_bind_text16(p,n,s.data(),int(s.size()*2),SQLITE_TRANSIENT));}
 void I(int n,int64_t v){SqlCheck(sqlite3_bind_int64(p,n,v));}int Step(){int r=sqlite3_step(p);SqlCheck(r);return r;}
 std::wstring T(int n){auto s=static_cast<const wchar_t*>(sqlite3_column_text16(p,n));return s?std::wstring(s,sqlite3_column_bytes16(p,n)/2):L"";}int64_t I(int n){return sqlite3_column_int64(p,n);}
};
inline int64_t Number(sqlite3* db,const char* sql){Query q(db,sql);return q.Step()==SQLITE_ROW?q.I(0):0;}
struct Transaction {sqlite3* db;bool committed=false;explicit Transaction(sqlite3* p):db(p){Sql(db,"BEGIN IMMEDIATE");}~Transaction(){if(!committed)sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);}void Commit(){Sql(db,"COMMIT");committed=true;}};
struct File {
 HANDLE h=INVALID_HANDLE_VALUE;File()=default;explicit File(HANDLE f):h(f){}~File(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}File(const File&)=delete;
 uint64_t Size(){LARGE_INTEGER s{};winrt::check_bool(GetFileSizeEx(h,&s));Need(s.QuadPart>=0,"不正なファイル容量です。");return uint64_t(s.QuadPart);}
 void Seek(uint64_t at){LARGE_INTEGER p{};p.QuadPart=at;winrt::check_bool(SetFilePointerEx(h,p,nullptr,FILE_BEGIN));}
 void Read(void* buffer, DWORD bytes) {
     const auto status = file_io::ReadExact(h, buffer, bytes);
     if (status == file_io::TransferStatus::Failed) winrt::throw_last_error();
     Need(status == file_io::TransferStatus::Complete, "ファイルが途中で切れています。");
 }
 void Write(const void* buffer, DWORD bytes) {
     const auto status = file_io::WriteExact(h, buffer, bytes);
     if (status == file_io::TransferStatus::Failed) winrt::throw_last_error();
     Need(status == file_io::TransferStatus::Complete, "ファイルの書込みが完了しませんでした。");
 }
 void Flush(){winrt::check_bool(FlushFileBuffers(h));}
};
inline bool Plain(const fs::path& p){auto a=GetFileAttributesW(p.c_str());return a!=INVALID_FILE_ATTRIBUTES&&!(a&FILE_ATTRIBUTE_REPARSE_POINT);}
inline void Directory(const fs::path& p){Need(!p.empty(),"保存先がありません。");auto full=fs::absolute(p).lexically_normal(),part=full.root_path();for(auto& c:full.relative_path()){part/=c;if(!fs::exists(part))Need(CreateDirectoryW(part.c_str(),nullptr)!=FALSE,"保存先を作成できません。");Need(Plain(part)&&fs::is_directory(part),"保存先のリンク・再解析ポイントは使用できません。");}}
inline void PlainAncestors(const fs::path& p){auto full=fs::absolute(p).lexically_normal(),part=full.root_path();for(auto& c:full.relative_path()){part/=c;Need(Plain(part),"ファイルや保存先のリンク・再解析ポイントは対象外です。");}}
inline std::wstring Unique(){GUID g{};winrt::check_hresult(CoCreateGuid(&g));wchar_t s[40]{};StringFromGUID2(g,s,40);return s;}
inline std::wstring Hex(const SourceDigest& a){std::wstring s;for(auto b:a){s+=L"0123456789abcdef"[b>>4];s+=L"0123456789abcdef"[b&15];}return s;}
inline bool ValidSha(const std::wstring& s){return s.size()==64&&s.find_first_not_of(L"0123456789abcdef")==s.npos;}
inline std::wstring Hash(const fs::path& p,Progress& progress){PlainAncestors(p);ThumbnailSource in(p.wstring());return Hex(in.Digest([&]{return !progress.cancel;}));}
inline bool ImageExtension(const fs::path& p){auto e=p.extension().wstring();return Same(e,L".png")||Same(e,L".jpg")||Same(e,L".jpeg")||Same(e,L".webp");}
inline void FreeSpace(const fs::path& p,uint64_t n){std::error_code ec;auto free=fs::space(p,ec).available;Need(!ec&&free>=64*MiB&&n<=free-64*MiB,"空き容量が不足しています（64MiBの余裕を確保します）。");}
inline std::wstring CopyVerified(const fs::path& from,const fs::path& to,Progress& progress,const std::function<bool()>& active={}){
 PlainAncestors(from);Need(Plain(to.parent_path())&&!fs::exists(to),"複製先が存在するか使用できません。");ThumbnailSource protectedSource(from.wstring());FreeSpace(to.parent_path(),protectedSource.size);
 File in(CreateFileW(from.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr));File out(CreateFileW(to.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));winrt::check_bool(in.h!=INVALID_HANDLE_VALUE&&out.h!=INVALID_HANDLE_VALUE);
 auto reservation=ReserveRam(65536);Need(bool(reservation),"複製用のメモリを確保できません。");std::vector<BYTE> bytes(65536);uint64_t done=0;
 while(done<protectedSource.size){progress.Check();Need(!active||active(),"古い複製要求を中止しました。");DWORD n=DWORD(std::min<uint64_t>(bytes.size(),protectedSource.size-done));in.Read(bytes.data(),n);out.Write(bytes.data(),n);done+=n;progress.done+=n;}out.Flush();CloseHandle(out.h);out.h=INVALID_HANDLE_VALUE;
 auto sha=Hex(protectedSource.Digest([&]{return !progress.cancel&&(!active||active());}));Need(Hash(to,progress)==sha,"複製内容のSHA検証に失敗しました。");return sha;
}
inline fs::path AvailableName(const fs::path& folder,const std::wstring& name){auto stem=fs::path(name).stem().wstring(),ext=fs::path(name).extension().wstring();for(int i=0;i<100000;++i){auto p=folder/(stem+(i?L" ("+std::to_wstring(i)+L")":L"")+ext);if(!fs::exists(p))return p;}throw std::runtime_error("同名ファイルが多すぎます。");}
inline std::wstring NewName(const std::wstring& s){Need(!s.empty()&&s.size()<=200&&s.find(L'\0')==s.npos,"リスト名は1～200文字で指定してください。");return s;}
}
