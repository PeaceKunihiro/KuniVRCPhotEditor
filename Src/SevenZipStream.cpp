#include "ViewerRuntime.h"
#include "SevenZip.h"
namespace {
struct Owned {HANDLE h=nullptr;~Owned(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);}void Close(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);h=nullptr;}};
std::wstring QuoteStream(const std::wstring& s){std::wstring out=L"\"";unsigned slash=0;for(wchar_t c:s){if(c==L'\\'){++slash;continue;}if(c==L'\"'){out.append(slash*2+1,L'\\');out+=c;}else{out.append(slash,L'\\');out+=c;}slash=0;}out.append(slash*2,L'\\');return out+L'\"';}
}
SevenZipStreamResult RunSevenZipSeparated(const SevenZipOptions& options,const std::vector<std::wstring>& args,const fs::path& directory,const std::wstring& password,std::atomic<bool>& cancel,const std::function<void(const void*,size_t)>& sink,uint64_t limit,DWORD timeout){
 if(options.executable.empty()||!fs::path(options.executable).is_absolute()||!fs::is_regular_file(options.executable)||!Same(fs::path(options.executable).filename().wstring(),L"7z.exe"))throw std::runtime_error("7z.exeの参照先を確認してください。");
 if(!password.empty())ValidateSevenZipPassword(options,password);
 SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};Owned inRead,inWrite,outRead,outWrite,errRead,errWrite;winrt::check_bool(CreatePipe(&inRead.h,&inWrite.h,&sa,8192));winrt::check_bool(CreatePipe(&outRead.h,&outWrite.h,&sa,0));winrt::check_bool(CreatePipe(&errRead.h,&errWrite.h,&sa,0));for(HANDLE h:{inWrite.h,outRead.h,errRead.h})winrt::check_bool(SetHandleInformation(h,HANDLE_FLAG_INHERIT,0));
 SIZE_T size=0;InitializeProcThreadAttributeList(nullptr,1,0,&size);std::vector<BYTE> memory(size);auto attrs=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(memory.data());winrt::check_bool(InitializeProcThreadAttributeList(attrs,1,0,&size));struct Cleanup{LPPROC_THREAD_ATTRIBUTE_LIST p;~Cleanup(){DeleteProcThreadAttributeList(p);}}cleanup{attrs};HANDLE inherited[]{inRead.h,outWrite.h,errWrite.h};winrt::check_bool(UpdateProcThreadAttribute(attrs,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,inherited,sizeof(inherited),nullptr,nullptr));
 Owned job,process,thread;job.h=CreateJobObjectW(nullptr,nullptr);winrt::check_bool(bool(job.h));JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_PROCESS_MEMORY|JOB_OBJECT_LIMIT_ACTIVE_PROCESS;limits.BasicLimitInformation.ActiveProcessLimit=1;limits.ProcessMemoryLimit=512ull*1024*1024;winrt::check_bool(SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&limits,sizeof(limits)));
 STARTUPINFOEXW startup{};startup.StartupInfo.cb=sizeof(startup);startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES;startup.StartupInfo.hStdInput=inRead.h;startup.StartupInfo.hStdOutput=outWrite.h;startup.StartupInfo.hStdError=errWrite.h;startup.lpAttributeList=attrs;
 auto cmd=QuoteStream(options.executable);for(auto& arg:args)cmd+=L" "+QuoteStream(arg);PROCESS_INFORMATION pi{};winrt::check_bool(CreateProcessW(options.executable.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|CREATE_SUSPENDED|EXTENDED_STARTUPINFO_PRESENT,nullptr,directory.empty()?nullptr:directory.c_str(),&startup.StartupInfo,&pi));process.h=pi.hProcess;thread.h=pi.hThread;
 struct Wait{HANDLE job,process;bool done=false;~Wait(){if(!done){TerminateJobObject(job,1);WaitForSingleObject(process,5000);}}}wait{job.h,process.h};if(!AssignProcessToJobObject(job.h,process.h)){TerminateProcess(process.h,1);winrt::throw_last_error();}winrt::check_bool(ResumeThread(thread.h)!=DWORD(-1));thread.Close();inRead.Close();outWrite.Close();errWrite.Close();
 if(!password.empty()){auto secret=winrt::to_string(password+L"\r\n"+password+L"\r\n");DWORD n=0;bool ok=WriteFile(inWrite.h,secret.data(),DWORD(secret.size()),&n,nullptr)&&n==secret.size();SecureZeroMemory(secret.data(),secret.size());if(!ok)throw std::runtime_error("7-Zipへのパスワード送信に失敗しました。");}inWrite.Close();
 SevenZipStreamResult result;auto began=GetTickCount64();
 for(;;){if(cancel||(timeout&&GetTickCount64()-began>timeout))throw std::runtime_error(cancel?"7-Zip処理を中止しました。":"7-Zip処理が制限時間を超えました。");bool received=false;
  for(int which=0;which<2;++which){auto pipe=which?errRead.h:outRead.h;DWORD available=0;if(!PeekNamedPipe(pipe,nullptr,0,nullptr,&available,nullptr)||!available)continue;BYTE buffer[32768];DWORD got=0;winrt::check_bool(ReadFile(pipe,buffer,std::min<DWORD>(sizeof(buffer),available),&got,nullptr));received=true;
   if(!which){if(got>limit-result.bytes)throw std::runtime_error("7-Zipの出力量が上限を超えました。");result.bytes+=got;if(sink)sink(buffer,got);else result.text.append(reinterpret_cast<const char*>(buffer),got);}
   else if(result.diagnostic.size()+got<=1048576)result.diagnostic.append(reinterpret_cast<const char*>(buffer),got);else result.truncated=true;
  }
  if(!received&&WaitForSingleObject(process.h,10)==WAIT_OBJECT_0){DWORD a=0,b=0;PeekNamedPipe(outRead.h,nullptr,0,nullptr,&a,nullptr);PeekNamedPipe(errRead.h,nullptr,0,nullptr,&b,nullptr);if(!a&&!b)break;}
 }
 winrt::check_bool(GetExitCodeProcess(process.h,&result.code));wait.done=true;return result;
}
