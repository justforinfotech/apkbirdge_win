// Private Win32 integration. No APK, file or network operations.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <userenv.h>
#include <shellapi.h>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include "ui_wire.hpp"
#include "owned_program_test_gate.hpp"
using namespace wire;
constexpr bool requireContainer=true;
struct Handle {
 HANDLE h=nullptr;
 ~Handle(){ reset(); }
 void reset(){ if(h&&h!=INVALID_HANDLE_VALUE) CloseHandle(h); h=nullptr; }
};
struct Profile {
 std::wstring name; PSID sid=nullptr;
 HRESULT close(){if(!sid)return S_OK;FreeSid(sid);sid=nullptr;const auto hr=DeleteAppContainerProfile(name.c_str());return FAILED(hr)?DeleteAppContainerProfile(name.c_str()):hr;}
 ~Profile(){close();}
};
struct Attr { LPPROC_THREAD_ATTRIBUTE_LIST ptr=nullptr; ~Attr(){if(ptr)DeleteProcThreadAttributeList(ptr);} };
bool write1(HANDLE h,char c){DWORD n=0;return WriteFile(h,&c,1,&n,nullptr)&&n==1;}
bool read1(HANDLE h,char& c){DWORD n=0;return ReadFile(h,&c,1,&n,nullptr)&&n==1;}

bool identity(HANDLE process,PSID expected){
 Handle tok;DWORD app=0,n=0;
 if(!OpenProcessToken(process,TOKEN_QUERY,&tok.h)||!GetTokenInformation(tok.h,TokenIsAppContainer,&app,sizeof(app),&n)||!app)return false;
 GetTokenInformation(tok.h,TokenCapabilities,nullptr,0,&n);
 if(n<sizeof(DWORD)||n>8192)return false;
 std::vector<unsigned char> cap(n); if(!GetTokenInformation(tok.h,TokenCapabilities,cap.data(),n,&n))return false;
 DWORD count=0;std::memcpy(&count,cap.data(),sizeof(count));if(count)return false;
 if(!expected)return true;
 GetTokenInformation(tok.h,TokenAppContainerSid,nullptr,0,&n);
 if(n<sizeof(TOKEN_APPCONTAINER_INFORMATION)||n>8192)return false;
 std::vector<unsigned char> sid(n);
 if(!GetTokenInformation(tok.h,TokenAppContainerSid,sid.data(),n,&n))return false;
 const auto info=reinterpret_cast<const TOKEN_APPCONTAINER_INFORMATION*>(sid.data());
 return info->TokenAppContainer&&EqualSid(info->TokenAppContainer,expected);
}
#include <cstdio>

template<typename Reader> bool recv(Reader read,unsigned kind,Bytes& p){
 std::array<unsigned char,7> h{};unsigned n=0;
 for(auto& x:h){char c=0;if(!read(c))return false;x=static_cast<unsigned char>(c);}
 if(!header(h,kind,n))return false;
 p.resize(n);for(auto& x:p){char c=0;if(!read(c))return false;x=static_cast<unsigned char>(c);}return true;
}
bool send(HANDLE h,unsigned kind,const Bytes& p){
 auto b=packet(kind,p);if(b.empty())return false;DWORD n=0;
 return WriteFile(h,b.data(),static_cast<DWORD>(b.size()),&n,nullptr)&&n==b.size();
}
// The private caller sends a normalized program. The reader never accepts an APK path.
bool recvProgram(HANDLE in,Bytes& b){
 std::array<unsigned char,4> len{};DWORD n=0;
 auto readExact=[&](unsigned char* ptr,unsigned size){while(size){if(!ReadFile(in,ptr,size,&n,nullptr)||!n)return false;ptr+=n;size-=n;}return true;};
 if(!readExact(len.data(),4))return false;
 const auto size=get32(len,0);if(size<4||size>engine::PROGRAM_CAP)return false;
 b.resize(size);return readExact(b.data(),size)&&pinnedProgram(b);
}
bool sendProgram(HANDLE out,const Bytes& body){
 Bytes packet;wire::u32(packet,static_cast<uint32_t>(body.size()));packet.insert(packet.end(),body.cbegin(),body.cend());
 DWORD n=0;return WriteFile(out,packet.data(),static_cast<DWORD>(packet.size()),&n,nullptr)&&n==packet.size();
}
// Native bounded owned test closure. Strict build cannot interpret before its own token check.
int worker(){
 if(requireContainer&&!identity(GetCurrentProcess(),nullptr))return 10;
 auto in=GetStdHandle(STD_INPUT_HANDLE),out=GetStdHandle(STD_OUTPUT_HANDLE);Bytes body;
 auto read=[&](char& c){return read1(in,c);};
 try {
   if(!recvProgram(in,body))return 11;
   auto program=engine::ProgramReader(body).parse();engine::VM vm(program);vm.start();
   for(unsigned seq=1;seq<=16;++seq){
     auto state=vm.frame(seq);uint32_t hit=0;Bytes layout;wire::u32(layout,vm.layoutId());DWORD wrote=0;if(!vm.layoutId()||!WriteFile(out,layout.data(),4,&wrote,nullptr)||wrote!=4)return 14;
     if(!frame(state,seq,&hit)||!send(out,FRAME,state))return 14;
     if(seq==16)return 0;
     char c=0;if(!read(c))return GetLastError()==ERROR_BROKEN_PIPE?0:13;
     bool pending=true;
     auto eventRead=[&](char& curr){if(pending){curr=c;pending=false;return true;}return read(curr);};
     if(!recv(eventRead,CLICK,body)||body.size()!=8||get32(body,0)!=seq)return 12;
     try {vm.click(get32(body,4));} catch(...) {return 12;}
   }
 } catch(...) {return 15;}
 return 0;
}
struct Outcome {bool ok=false;std::wstring error;};
Outcome exchange(Profile& profile,bool interactive,const Bytes& program){
 Outcome o;
 auto fail=[&](const wchar_t* s){auto code=GetLastError();o.error=std::wstring(s)+L" ("+std::to_wstring(code)+L").";return o;};
 constexpr DWORD attrCount=requireContainer?2:1;
 SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};Handle requestRd,requestWr,responseRd,responseWr;
 if(!CreatePipe(&requestRd.h,&requestWr.h,&sa,0)||!CreatePipe(&responseRd.h,&responseWr.h,&sa,0)||
    !SetHandleInformation(requestWr.h,HANDLE_FLAG_INHERIT,0)||!SetHandleInformation(responseRd.h,HANDLE_FLAG_INHERIT,0))return fail(L"Pipe setup failed");
 SIZE_T bytes=0;InitializeProcThreadAttributeList(nullptr,attrCount,0,&bytes);if(!bytes||bytes>65536)return fail(L"Attribute sizing failed");
 std::vector<unsigned char> store(bytes);Attr attr;auto attrs=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(store.data());
 if(!InitializeProcThreadAttributeList(attrs,attrCount,0,&bytes))return fail(L"Attribute setup failed");
 attr.ptr=attrs;
 SECURITY_CAPABILITIES caps{};caps.AppContainerSid=profile.sid;
 HANDLE only[]={requestRd.h,responseWr.h};
 if((requireContainer&&!UpdateProcThreadAttribute(attrs,0,PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,&caps,sizeof(caps),nullptr,nullptr))||
    !UpdateProcThreadAttribute(attrs,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,only,sizeof(only),nullptr,nullptr))return fail(L"Restricted worker settings unavailable");
 wchar_t self[32768]{},sys[MAX_PATH]{},root[MAX_PATH]{},local[MAX_PATH]{};
 DWORD a=GetModuleFileNameW(nullptr,self,32768), b=GetSystemDirectoryW(sys,MAX_PATH), d=GetWindowsDirectoryW(root,MAX_PATH), e=GetEnvironmentVariableW(L"LOCALAPPDATA",local,MAX_PATH);
 if(!a||a>=32768||!b||b>=MAX_PATH||!d||d>=MAX_PATH||!e||e>=MAX_PATH)return fail(L"System paths unavailable");
 auto cmd=L"\""+std::wstring(self)+L"\" --owned-engine-worker";
 auto env=L"LOCALAPPDATA="+std::wstring(local)+L'\0'+L"SystemRoot="+root+L'\0';
 Handle job{CreateJobObjectW(nullptr,nullptr)};JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim{};
 lim.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_ACTIVE_PROCESS|JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_PROCESS_MEMORY;
 lim.BasicLimitInformation.ActiveProcessLimit=1;lim.ProcessMemoryLimit=128u*1024u*1024u;
 if(!job.h||!SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&lim,sizeof(lim)))return fail(L"Restricted job unavailable");
 STARTUPINFOEXW startup{};startup.StartupInfo.cb=sizeof(startup);startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
 startup.StartupInfo.hStdInput=requestRd.h;startup.StartupInfo.hStdOutput=responseWr.h;startup.StartupInfo.hStdError=responseWr.h;startup.lpAttributeList=attrs;
 PROCESS_INFORMATION pi{};
 const DWORD flags=EXTENDED_STARTUPINFO_PRESENT|CREATE_NO_WINDOW|CREATE_SUSPENDED|CREATE_UNICODE_ENVIRONMENT;
 if(!CreateProcessW(self,cmd.data(),nullptr,nullptr,TRUE,flags,env.data(),sys,&startup.StartupInfo,&pi))return fail(L"Restricted worker could not start");
 Handle proc{pi.hProcess},thread{pi.hThread};
 if(!AssignProcessToJobObject(job.h,proc.h)){auto x=fail(L"Could not assign restricted job");TerminateProcess(proc.h,9);WaitForSingleObject(proc.h,1500);return x;}
 // Wait before freeing the temporary profile, including on unsuccessful IPC.
 struct Guard{HANDLE h;~Guard(){if(WaitForSingleObject(h,0)!=WAIT_OBJECT_0){TerminateProcess(h,9);WaitForSingleObject(h,1500);}}} guard{proc.h};
 if(requireContainer&&!identity(proc.h,profile.sid)){o.error=L"AppContainer SID or zero-capability token not confirmed.";return o;}
 requestRd.reset();responseWr.reset();
 if(ResumeThread(thread.h)!=1)return fail(L"Restricted worker could not resume");
 auto read=[&](char& c){const auto start=GetTickCount64();do{DWORD n=0;if(!PeekNamedPipe(responseRd.h,nullptr,0,nullptr,&n,nullptr))return false;if(n)return read1(responseRd.h,c);if(WaitForSingleObject(proc.h,0)==WAIT_OBJECT_0)return false;Sleep(20);}while(GetTickCount64()-start<1800);return false;};

 if(!sendProgram(requestWr.h,program)){o.error=L"Start failed";return o;}
 Bytes body;uint32_t hit=0;Bytes layout(4);auto readLayout=[&](){for(auto& x:layout){char c;if(!read(c))return false;x=static_cast<unsigned char>(c);}return program.size()&&get32(layout,0)!=0;};
 if(!readLayout()||!recv(read,FRAME,body)||!frame(body,1,&hit)||!hit){o.error=L"Invalid first frame";return o;}

 const auto stdoutHandle=GetStdHandle(STD_OUTPUT_HANDLE), stdinHandle=GetStdHandle(STD_INPUT_HANDLE);
 DWORD layoutWrote=0; auto sendLayout=[&](){return WriteFile(stdoutHandle,layout.data(),4,&layoutWrote,nullptr)&&layoutWrote==4;};
 if(!interactive||!sendLayout()||!send(stdoutHandle,FRAME,body))return {false,L"Could not export initial frame"};
 Bytes click;auto input=[&](char& c){return read1(stdinHandle,c);};
 if(!recv(input,CLICK,click)||click.size()!=8||get32(click,0)!=1)return {false,L"Invalid click"};
 const auto rid=get32(click,4);bool allowed=false;
 for(size_t i=5;i<body.size();i+=6+body[i+5])if(get32(body,i)==rid&&body[i+4]==1)allowed=true;
 if(!allowed||!send(requestWr.h,CLICK,click))return {false,L"Invalid click target"};
 requestWr.reset();DWORD code=255;
 if(!readLayout()||!recv(read,FRAME,body)||!frame(body,2)||WaitForSingleObject(proc.h,1800)!=WAIT_OBJECT_0||!GetExitCodeProcess(proc.h,&code)||code)return {false,L"Invalid final frame"};
 char extra=0;DWORD n=0;
 if(ReadFile(responseRd.h,&extra,1,&n,nullptr)||GetLastError()!=ERROR_BROKEN_PIPE)return {false,L"Unexpected data"};
 if(!sendLayout()||!send(stdoutHandle,FRAME,body))return {false,L"Could not export final frame"};
 return {true,L""};
}
Outcome trial(bool interactive,const Bytes& program){
 Profile p{L"APKBridge.UiCanary."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())};
 if(requireContainer){auto hr=CreateAppContainerProfile(p.name.c_str(),L"APKBridge private transport",L"Inert transport only",nullptr,0,&p.sid);
   if(FAILED(hr)||!p.sid){p.sid=nullptr;return {false,L"AppContainer unavailable; no worker launched"};}}
 auto result=exchange(p,interactive,program);if(FAILED(p.close()))return {false,L"Profile cleanup unconfirmed"};return result;
}
int wmain(int argc,wchar_t** argv){
 if(argc==2&&std::wstring_view(argv[1])==L"--owned-engine-worker")return worker();

 if(argc!=1)return 2;
 Bytes program;if(!recvProgram(GetStdHandle(STD_INPUT_HANDLE),program)){fwprintf(stderr,L"Program outside private owned admission or incomplete input\n");return 3;}
 auto o=trial(true,program);if(!o.ok){fwprintf(stderr,L"%ls\n",o.error.c_str());return 4;}return 0;
}
