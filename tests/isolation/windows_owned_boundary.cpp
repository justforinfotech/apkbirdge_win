// Private, defensive broker proof. Fixed trusted canary only, never accepts APK bytes.
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <userenv.h>
#include <cstdio>
#include <string>
#include <vector>
#include <array>
#include <cstring>
struct Handle { HANDLE h=nullptr; ~Handle(){ reset(); } void reset(){if(h && h!=INVALID_HANDLE_VALUE)CloseHandle(h);h=nullptr;} };
struct Profile { std::wstring name; PSID sid=nullptr; ~Profile(){if(sid){FreeSid(sid);DeleteAppContainerProfile(name.c_str());}} };
struct Attr { LPPROC_THREAD_ATTRIBUTE_LIST list=nullptr; ~Attr(){if(list)DeleteProcThreadAttributeList(list);} };
constexpr std::array<unsigned char,11> ping={'A','B','0','1',1,1,0,0,0,0,0};
constexpr std::array<unsigned char,15> pong={'A','B','0','1',1,1,0,4,0,0,0,'p','o','n','g'};
int fail(const char* layer){auto error=GetLastError();std::fprintf(stderr,"INCONCLUSIVE: %s (%lu)\n",layer,(unsigned long)error);return 2;}
bool read_exact(HANDLE h,void* ptr,DWORD count){auto* dst=static_cast<unsigned char*>(ptr);while(count){DWORD n=0;if(!ReadFile(h,dst,count,&n,nullptr)||!n)return false;dst+=n;count-=n;}return true;}
#include "owned_probes.hpp"
bool token_is_restricted(){
  Handle t;DWORD flag=0,n=0;
  if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&t.h)||!GetTokenInformation(t.h,TokenIsAppContainer,&flag,sizeof(flag),&n)||!flag)return false;
  GetTokenInformation(t.h,TokenCapabilities,nullptr,0,&n);
  if(n<sizeof(DWORD)||n>8192)return false;
  std::vector<unsigned char> data(n);
  if(!GetTokenInformation(t.h,TokenCapabilities,data.data(),n,&n))return false;
  DWORD count=1;std::memcpy(&count,data.data(),sizeof(count));return count==0;
}
int worker(const wchar_t* mode,const wchar_t* path,unsigned short port){
  if(!token_is_restricted())return 3;
  if(std::wstring(mode)==L"file")return probes::file(path);
  if(std::wstring(mode)==L"loopback")return probes::loopback(port,"restricted");
  if(std::wstring(mode)==L"child"){wchar_t image[32768]{};auto n=GetModuleFileNameW(nullptr,image,32768);return n&&n<32768?probes::child(image):7;}
  std::array<unsigned char,11> input{};auto in=GetStdHandle(STD_INPUT_HANDLE),out=GetStdHandle(STD_OUTPUT_HANDLE);
  if(!read_exact(in,input.data(),DWORD(input.size()))||input!=ping)return 4;
  unsigned char extra=0;DWORD n=0;
  // Expect broker to close its input handle after one request. Not a streaming API.
  if(ReadFile(in,&extra,1,&n,nullptr)||GetLastError()!=ERROR_BROKEN_PIPE)return 4;
  return WriteFile(out,pong.data(),DWORD(pong.size()),&n,nullptr)&&n==pong.size()?0:5;
}
int trial(const wchar_t* mode,const wchar_t* path,unsigned short port){
  Profile p{L"APKBridge.Private."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())};
  const auto rc=CreateAppContainerProfile(p.name.c_str(),L"APKBridge owned check",L"APKBridge owned broker proof",nullptr,0,&p.sid);
  if(FAILED(rc)||!p.sid){std::fprintf(stderr,"INCONCLUSIVE: AppContainer profile HRESULT 0x%08lx\n",(unsigned long)rc);return 2;}
  SECURITY_ATTRIBUTES inheritable{sizeof(inheritable),nullptr,TRUE};Handle requestRd,requestWr,responseRd,responseWr;
  if(!CreatePipe(&requestRd.h,&requestWr.h,&inheritable,0)||!CreatePipe(&responseRd.h,&responseWr.h,&inheritable,0)||
      !SetHandleInformation(requestWr.h,HANDLE_FLAG_INHERIT,0)||!SetHandleInformation(responseRd.h,HANDLE_FLAG_INHERIT,0))return fail("pipe setup");
  SIZE_T bytes=0;InitializeProcThreadAttributeList(nullptr,2,0,&bytes);if(!bytes||bytes>65536)return fail("attribute size");
  std::vector<unsigned char> backing(bytes);Attr a;
  auto list=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(backing.data());
  if(!InitializeProcThreadAttributeList(list,2,0,&bytes))return fail("attribute setup");a.list=list;
  SECURITY_CAPABILITIES caps{};caps.AppContainerSid=p.sid;
  HANDLE only[]={requestRd.h,responseWr.h};
  if(!UpdateProcThreadAttribute(list,0,PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,&caps,sizeof(caps),nullptr,nullptr)||
     !UpdateProcThreadAttribute(list,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,only,sizeof(only),nullptr,nullptr))return fail("explicit handles and token");
  wchar_t exe[32768]{},system[MAX_PATH]{},root[MAX_PATH]{},local[MAX_PATH]{};
  const DWORD ex=GetModuleFileNameW(nullptr,exe,32768), sy=GetSystemDirectoryW(system,MAX_PATH), rt=GetWindowsDirectoryW(root,MAX_PATH), lo=GetEnvironmentVariableW(L"LOCALAPPDATA",local,MAX_PATH);
  if(!ex||ex>=32768||!sy||sy>=MAX_PATH||!rt||rt>=MAX_PATH||!lo||lo>=MAX_PATH)return fail("system paths");
  auto cmd=L"\""+std::wstring(exe)+L"\" --owned-worker "+mode+L" \""+path+L"\" "+std::to_wstring(port);
  auto env=L"LOCALAPPDATA="+std::wstring(local)+L'\0'+L"SystemRoot="+root+L'\0';
  STARTUPINFOEXW si{};si.StartupInfo.cb=sizeof(si);si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;si.StartupInfo.hStdInput=requestRd.h;si.StartupInfo.hStdOutput=responseWr.h;si.StartupInfo.hStdError=responseWr.h;si.lpAttributeList=list;
  Handle job{CreateJobObjectW(nullptr,nullptr)};JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim{};
  lim.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_ACTIVE_PROCESS|JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_PROCESS_MEMORY;
  lim.BasicLimitInformation.ActiveProcessLimit=1;lim.ProcessMemoryLimit=128u*1024u*1024u;
  if(!job.h||!SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&lim,sizeof(lim)))return fail("job configure");
  PROCESS_INFORMATION pi{};
  const DWORD flags=EXTENDED_STARTUPINFO_PRESENT|CREATE_NO_WINDOW|CREATE_SUSPENDED|CREATE_UNICODE_ENVIRONMENT;
  if(!CreateProcessW(exe,cmd.data(),nullptr,nullptr,TRUE,flags,env.data(),system,&si.StartupInfo,&pi))return fail("restricted process create");
  Handle proc{pi.hProcess},thread{pi.hThread};
  if(!AssignProcessToJobObject(job.h,proc.h)){const int n=fail("assign restricted job");TerminateProcess(proc.h,9);return n;}
  requestRd.reset();responseWr.reset();
  DWORD wrote=0;
  if(!WriteFile(requestWr.h,ping.data(),DWORD(ping.size()),&wrote,nullptr)||wrote!=ping.size())return fail("send owned ping");
  requestWr.reset();
  if(ResumeThread(thread.h)!=1)return fail("resume restricted worker");
  if(WaitForSingleObject(proc.h,5000)!=WAIT_OBJECT_0)return fail("restricted worker timeout/wait");
  DWORD exit=0;std::array<unsigned char,15> actual{};DWORD extra=0;
  if(std::wstring(mode)!=L"ping"){
    if(!GetExitCodeProcess(proc.h,&exit))return fail("owned probe result");
    if(std::wstring(mode)==L"loopback") {
      std::array<char,512> diag{};DWORD avail=0,len=0;
      if(PeekNamedPipe(responseRd.h,nullptr,0,nullptr,&avail,nullptr)&&avail&&avail<diag.size()&&
         ReadFile(responseRd.h,diag.data(),avail,&len,nullptr)&&len==avail) {
        const std::string text(diag.data(),len);
        if(text.rfind("NETWORK role=restricted stage=",0)==0 && text.back()=='\n' && text.find('\n')==text.size()-1)std::fwrite(text.data(),1,text.size(),stdout);
      }
    }
    std::printf("%ls: restricted normal API result=%lu\n",mode,(unsigned long)exit);
    return exit==probes::observed_deny?0:2;
  }
  if(!GetExitCodeProcess(proc.h,&exit)||exit){std::fprintf(stderr,"INCONCLUSIVE: worker exit %lu\n",(unsigned long)exit);return 2;}
  if(!read_exact(responseRd.h,actual.data(),DWORD(actual.size()))||actual!=pong||
     PeekNamedPipe(responseRd.h,nullptr,0,nullptr,&extra,nullptr)&&extra)return fail("owned pong");
  std::puts("PASS: AppContainer token with zero capabilities and owned request/reply over an explicit handle list");return 0;
}

int wmain(int argc,wchar_t** argv){
  if(argc==2&&std::wstring(argv[1])==L"--owned-inert")return 0;
  if(argc==5&&std::wstring(argv[1])==L"--owned-worker")return worker(argv[2],argv[3],static_cast<unsigned short>(std::wcstoul(argv[4],nullptr,10)));
  if(argc==1)return trial(L"ping",L"-",0);
  const bool controlsOnly=argc==3&&std::wstring(argv[1])==L"--owned-controls";
  const bool netOnly=argc==2&&std::wstring(argv[1])==L"--owned-network-diagnostic";
  if(argc!=2&&!controlsOnly)return 1;
  const wchar_t* sentinel=argv[controlsOnly?2:1];
  const auto mode=std::wstring(sentinel);
  wchar_t self[32768]{};const DWORD n=GetModuleFileNameW(nullptr,self,32768);
  if(!n||n>=32768||mode.find(L'"')!=std::wstring::npos)return 2;
  probes::Winsock w;probes::Socket listener{socket(AF_INET,SOCK_STREAM,IPPROTO_TCP)};
  sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);int len=sizeof(a);
  if(!w.ready||listener.id==INVALID_SOCKET||bind(listener.id,reinterpret_cast<sockaddr*>(&a),sizeof(a))||listen(listener.id,4)||getsockname(listener.id,reinterpret_cast<sockaddr*>(&a),&len))return fail("owned listener setup");
  const auto port=ntohs(a.sin_port);
  if(netOnly){
    if(probes::loopback(port,"ordinary"))return fail("owned network positive control");
    return trial(L"loopback",L"-",port);
  }
  if(probes::file(sentinel)||probes::loopback(port,"ordinary")||probes::child(self))return fail("owned positive control");
  std::puts("PASS: ordinary owned file, local listener, and inert child controls");
  if(controlsOnly)return 0;
  if(trial(L"ping",L"-",0))return 2;
  bool all=true;for(auto check:{L"file",L"loopback",L"child"})if(trial(check,sentinel,port))all=false;
  return all?0:2;
}
