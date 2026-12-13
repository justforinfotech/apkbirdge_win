#pragma once
// Exercise normal APIs against an owned temp file, owned loopback listener and
// this binary's inert mode. Unexpected failures are not credited as denial.
#include <cwchar>
namespace probes {
constexpr int observed_allow=0, observed_deny=6, inconclusive=7;
inline int file(const wchar_t* path){
  Handle f{CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)};
  if(f.h==INVALID_HANDLE_VALUE){auto e=GetLastError();return e==ERROR_ACCESS_DENIED?observed_deny:inconclusive;}
  char tag[4]{};return read_exact(f.h,tag,sizeof(tag))&&!std::memcmp(tag,"OWND",4)?observed_allow:inconclusive;
}
struct Winsock{bool ready=false;Winsock(){WSADATA d{};ready=WSAStartup(MAKEWORD(2,2),&d)==0;}~Winsock(){if(ready)WSACleanup();}};
struct Socket{SOCKET id=INVALID_SOCKET;~Socket(){if(id!=INVALID_SOCKET)closesocket(id);}};
inline int loopback(unsigned short port,const char* role){
  const auto result=[&](const char* stage,int native,int verdict){
    std::fprintf(stderr,"NETWORK role=%s stage=%s native=%d verdict=%d\n",role,stage,native,verdict);
    return verdict;
  };
  WSADATA data{};
  const int startup=WSAStartup(MAKEWORD(2,2),&data);
  if(startup)return result("WSAStartup",startup,inconclusive);
  struct Cleanup { ~Cleanup(){WSACleanup();} } cleanup;
  if(!port)return result("port configuration",0,inconclusive);
  Socket s{socket(AF_INET,SOCK_STREAM,IPPROTO_TCP)};
  if(s.id==INVALID_SOCKET){const int e=WSAGetLastError();return result("socket",e,e==WSAEACCES?observed_deny:inconclusive);}
  sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);a.sin_port=htons(port);
  u_long nonblock=1;if(ioctlsocket(s.id,FIONBIO,&nonblock)!=0)return result("ioctlsocket",WSAGetLastError(),inconclusive);
  if(connect(s.id,reinterpret_cast<sockaddr*>(&a),sizeof(a))==0)return result("connect",0,observed_allow);
  const int err=WSAGetLastError();
  if(err!=WSAEWOULDBLOCK)return result("connect",err,err==WSAEACCES?observed_deny:inconclusive);
  fd_set success{},failure{};FD_SET(s.id,&success);FD_SET(s.id,&failure);timeval deadline{2,0};
  const int rc=select(0,nullptr,&success,&failure,&deadline);
  if(rc==0)return result("select timeout",0,inconclusive);
  if(rc==SOCKET_ERROR)return result("select",WSAGetLastError(),inconclusive);
  int error=0,size=sizeof(error);
  if(getsockopt(s.id,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&error),&size)!=0)return result("getsockopt",WSAGetLastError(),inconclusive);
  if(error==0&&FD_ISSET(s.id,&success)&&!FD_ISSET(s.id,&failure))return result("SO_ERROR (connected)",0,observed_allow);
  return result("SO_ERROR",error,error==WSAEACCES?observed_deny:inconclusive);
}
inline int child(const wchar_t* self){
  auto cmd=L"\""+std::wstring(self)+L"\" --owned-inert";STARTUPINFOW s{};s.cb=sizeof(s);PROCESS_INFORMATION p{};
  if(!CreateProcessW(self,cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&s,&p)){
    auto e=GetLastError();
    // Active process limit can manifest as an explicit Windows quota error.
    return e==ERROR_ACCESS_DENIED||e==ERROR_CHILD_PROCESS_BLOCKED||e==ERROR_NOT_ENOUGH_QUOTA?observed_deny:inconclusive;
  }
  Handle pr{p.hProcess},th{p.hThread};DWORD result=1;
  if(WaitForSingleObject(pr.h,1000)!=WAIT_OBJECT_0){TerminateProcess(pr.h,3);return inconclusive;}
  return GetExitCodeProcess(pr.h,&result)&&result==0?observed_allow:inconclusive;
}
}
