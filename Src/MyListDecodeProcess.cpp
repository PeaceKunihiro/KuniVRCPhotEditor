#include "MyListInternal.h"
#include "ImageDecode.h"
#include "Performance.h"
namespace mylist {
namespace {
struct Handle{HANDLE h=nullptr;~Handle(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);}};
std::wstring Quote(const std::wstring& value){Need(value.find(L'"')==value.npos,"パスに使用できない文字があります。");std::wstring out=L"\""+value;size_t slash=0;for(size_t i=value.size();i&&value[i-1]==L'\\';--i)++slash;out.append(slash,L'\\');return out+L'"';}
struct Header{char magic[8];uint32_t width,height;SourceDigest digest;};
fs::path Executable(){wchar_t p[32768]{};Need(GetModuleFileNameW(nullptr,p,ARRAYSIZE(p))!=0,"実行ファイルの場所を取得できません。");return p;}
bool Under(const fs::path& root,const fs::path& path){auto prefix=fs::absolute(root).lexically_normal().wstring()+L"\\",value=fs::absolute(path).lexically_normal().wstring();return value.size()>prefix.size()&&_wcsnicmp(value.c_str(),prefix.c_str(),prefix.size())==0;}
}
int RunDecodeWorker(const wchar_t* const* args){int result=1;fs::path output;bool outputAllowed=false;try{
 fs::path input=args[2];
 output=args[3];
 const auto exe=Executable().parent_path();
 bool permitted=Under(exe/L"Data"/L"MyLists"/L"stage",output);
#ifdef KUNI_ENABLE_TESTS
 const auto stage=output.parent_path();
 permitted=permitted||Under(exe/L"self-test-data"/L"Data"/L"MyLists"/L"stage",output)||
     (stage.filename()==L"stage"&&stage.parent_path().filename()==L"MyLists"&&
     stage.parent_path().parent_path().filename()==L"Data"&&PathInTestRun(output,InheritedTestRun()));
#endif
 Need(permitted&&output.filename().wstring().rfind(L"decode-",0)==0&&output.extension()==L".bin",
     "デコード出力先が不正です。");
 PlainAncestors(output.parent_path());Need(!fs::exists(output),"デコード出力先が存在します。");outputAllowed=true;
 auto w=std::stoull(args[4]),h=std::stoull(args[5]),budget=std::stoull(args[6]);Need(w>0&&h>0&&w<=MAXUINT&&h<=MAXUINT&&budget>=MiB&&budget<=2*GiB,"デコード予算・寸法が範囲外です。");Progress p;auto pixels=DecodeImageLocal(input,UINT(w),UINT(h),budget,p);Header header{};memcpy(header.magic,"KPEPIX01",8);header.width=pixels.width;header.height=pixels.height;header.digest=ThumbnailBoundDigest(ThumbnailDigest(&header.width,8),pixels.data);FreeSpace(output.parent_path(),sizeof(header)+pixels.data.size());File file(CreateFileW(output.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));winrt::check_bool(file.h!=INVALID_HANDLE_VALUE);file.Write(&header,sizeof(header));for(size_t at=0;at<pixels.data.size();){DWORD n=DWORD(std::min<size_t>(65536,pixels.data.size()-at));file.Write(pixels.data.data()+at,n);at+=n;}file.Flush();result=0;
 }catch(const std::exception& e){if(outputAllowed)try{auto name=output;name+=L".error";if(!fs::exists(name)&&Plain(name.parent_path())){File file(CreateFileW(name.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));if(file.h!=INVALID_HANDLE_VALUE){auto structured=dynamic_cast<const image::Error*>(&e);std::string text=structured?image::ErrorPacket(*structured):image::ErrorPacket(image::Error(image::Failure::Codec,e.what()));text.resize(std::min<size_t>(text.size(),8192));file.Write(text.data(),DWORD(text.size()));file.Flush();}}}catch(...){}}
 catch(...){}return result;
}
Pixels DecodeImage(const fs::path& path,UINT width,UINT height,uint64_t budget,Progress& progress){
 image::Request request;request.check=[&]{progress.Check();};auto admission=perf::Acquire(nullptr,request);
 progress.Check();Need(budget>=MiB&&budget<=2*GiB,"画像検証用のメモリが不足しています。");auto exe=Executable();auto root=AppDirectory();
 if(root.empty()){
     root=exe.parent_path();
#ifdef KUNI_ENABLE_TESTS
     if(Under(root/L"self-test-data",path))root/=L"self-test-data";
#endif
 }
 auto stage=root/L"Data"/L"MyLists"/L"stage";Directory(stage);auto output=stage/(L"decode-"+Unique()+L".bin");auto error=output;error+=L".error";
 struct Cleanup{fs::path output,error;~Cleanup(){for(auto& p:{output,error}){std::error_code ec;if(Plain(p)&&fs::is_regular_file(p,ec))DeleteFileW(p.c_str());}}}cleanup{output,error};
 Handle job,process,thread;job.h=CreateJobObjectW(nullptr,nullptr);winrt::check_bool(bool(job.h));JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};limit.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_PROCESS_MEMORY|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;limit.BasicLimitInformation.ActiveProcessLimit=1;limit.ProcessMemoryLimit=SIZE_T(budget+128*MiB);winrt::check_bool(SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&limit,sizeof(limit)));
 auto command=Quote(exe.wstring())+L" --mylist-decode-worker "+Quote(fs::absolute(path).wstring())+L" "+Quote(output.wstring())+L" "+std::to_wstring(std::max(1u,width))+L" "+std::to_wstring(std::max(1u,height))+L" "+std::to_wstring(budget);STARTUPINFOW startup{sizeof(startup)};PROCESS_INFORMATION pi{};winrt::check_bool(CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_SUSPENDED|CREATE_NO_WINDOW|(perf::Background()?BELOW_NORMAL_PRIORITY_CLASS:0),nullptr,exe.parent_path().c_str(),&startup,&pi));process.h=pi.hProcess;thread.h=pi.hThread;
 struct Join{HANDLE job,process;bool done=false;~Join(){if(!done){TerminateJobObject(job,1);WaitForSingleObject(process,5000);}}}join{job.h,process.h};if(!AssignProcessToJobObject(job.h,process.h)){TerminateProcess(process.h,1);winrt::throw_last_error();}winrt::check_bool(ResumeThread(thread.h)!=DWORD(-1));auto began=GetTickCount64();while(WaitForSingleObject(process.h,20)!=WAIT_OBJECT_0){progress.Check();Need(GetTickCount64()-began<30000,"画像デコードが制限時間を超えました。");}join.done=true;progress.Check();DWORD code=1;winrt::check_bool(GetExitCodeProcess(process.h,&code));
 if(code){std::string message="画像ワーカーが正常終了しませんでした。";if(fs::exists(error)&&Plain(error)){File in(CreateFileW(error.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));if(in.h!=INVALID_HANDLE_VALUE&&in.Size()<=8192){message.resize(size_t(in.Size()));in.Read(message.data(),DWORD(message.size()));}}throw image::ParseErrorPacket(message);}
 File in(CreateFileW(output.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));winrt::check_bool(in.h!=INVALID_HANDLE_VALUE);PlainAncestors(output);Header header{};Need(in.Size()>=sizeof(header),"画像ワーカー出力が不足しています。");in.Read(&header,sizeof(header));Need(memcmp(header.magic,"KPEPIX01",8)==0&&header.width&&header.height&&uint64_t(header.width)*header.height<=budget/4,"画像ワーカー出力の寸法が不正です。");auto count=size_t(header.width)*header.height*4;Need(in.Size()==sizeof(header)+count,"画像ワーカー出力の容量が不正です。");Pixels pixels{header.width,header.height,std::vector<BYTE>(count)};for(size_t at=0;at<count;){progress.Check();DWORD n=DWORD(std::min<size_t>(65536,count-at));in.Read(pixels.data.data()+at,n);at+=n;}Need(ThumbnailBoundDigest(ThumbnailDigest(&header.width,8),pixels.data)==header.digest,"画像ワーカー出力のSHAが一致しません。");return pixels;
}
}
