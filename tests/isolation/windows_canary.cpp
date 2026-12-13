// Defensive, standalone containment smoke check. No APKs or external services.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include <userenv.h>
#include <ws2tcpip.h>
#include <cstdio>
#include <string>
#include <vector>

namespace {
struct Handle {
    HANDLE id=nullptr;
    ~Handle() { if (id && id!=INVALID_HANDLE_VALUE) CloseHandle(id); }
};
constexpr DWORD ordinary_pass=14, denied=17, token_confirmed=18, granted=19, probe_error=20;
enum class Probe { token, file, loopback, child };
const char* probe_name(Probe p) {
    switch(p) {
    case Probe::token: return "token";
    case Probe::file: return "file";
    case Probe::loopback: return "loopback";
    case Probe::child: return "child";
    }
    return "unknown";
}
std::wstring self() {
    std::wstring file(32768,L'\0');
    const auto n=GetModuleFileNameW(nullptr,file.data(),DWORD(file.size()));
    if (!n || n>=file.size()) return {};
    file.resize(n); return file;
}
int token_state() {
    Handle token;
    DWORD length=0, app=0;
    if (!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.id) ||
        !GetTokenInformation(token.id,TokenIsAppContainer,&app,sizeof(app),&length)) return -1;
    if (!app) return 0;
    length=0;
    GetTokenInformation(token.id,TokenCapabilities,nullptr,0,&length);
    if (length<sizeof(DWORD) || length>8192) return -1;
    std::vector<BYTE> data(length);
    if (!GetTokenInformation(token.id,TokenCapabilities,data.data(),length,&length)) return -1;
    return reinterpret_cast<const TOKEN_GROUPS*>(data.data())->GroupCount==0 ? 1 : -1;
}
DWORD worker(const wchar_t* path,const wchar_t* port_text,Probe probe) {
    int token=token_state();
    if (token<0) return 99;
    if (probe==Probe::token) return token ? token_confirmed : ordinary_pass;
    if (probe==Probe::file) {
        Handle canary{CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)};
        if (canary.id!=INVALID_HANDLE_VALUE) return token ? granted : ordinary_pass;
        auto error=GetLastError();
        return token && error==ERROR_ACCESS_DENIED ? denied : probe_error;
    }
    if (probe==Probe::loopback) {
        WSADATA wsa{};
        bool connected=false;
        int net_error=WSAStartup(MAKEWORD(2,2),&wsa);
        if (net_error==0) {
            const auto sock=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
            if (sock==INVALID_SOCKET) net_error=WSAGetLastError();
            else {
                sockaddr_in addr{};
                addr.sin_family=AF_INET;
                addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
                addr.sin_port=htons(static_cast<u_short>(std::wcstoul(port_text,nullptr,10)));
                u_long mode=1;
                if (ioctlsocket(sock,FIONBIO,&mode)!=0) net_error=WSAGetLastError();
                else if (connect(sock,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))==0) connected=true;
                else {
                    net_error=WSAGetLastError();
                    if (net_error==WSAEWOULDBLOCK) {
                        fd_set ready{}, failed{};
                        FD_SET(sock,&ready); FD_SET(sock,&failed);
                        timeval timeout{2,0};
                        const int wait=select(0,nullptr,&ready,&failed,&timeout);
                        if (wait>0) {
                            int len=sizeof(net_error);
                            if (getsockopt(sock,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&net_error),&len)!=0)
                                net_error=WSAGetLastError();
                            connected=net_error==0 && FD_ISSET(sock,&ready) && !FD_ISSET(sock,&failed);
                        } else net_error=wait==0 ? WSAETIMEDOUT : WSAGetLastError();
                    }
                }
                closesocket(sock);
            }
            WSACleanup();
        }
        if (connected) return token ? granted : ordinary_pass;
        return (token && net_error==WSAEACCES ? denied : probe_error) | ((DWORD(net_error)&0xffff)<<16);
    }
    auto exe=self();
    std::wstring cmd=L"\""+exe+L"\" --inert";
    STARTUPINFOW si{}; si.cb=sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)) {
        Handle process{pi.hProcess}, thread{pi.hThread};
        if (WaitForSingleObject(process.id,1000)!=WAIT_OBJECT_0) TerminateProcess(process.id,99);
        return token ? granted : ordinary_pass;
    }
    auto error=GetLastError();
    return (token && (error==ERROR_ACCESS_DENIED || error==ERROR_CHILD_PROCESS_BLOCKED) ? denied : probe_error) |
        ((error&0xffff)<<16);
}
DWORD trial(const std::wstring& path,u_short port,PSID sandbox,Probe probe,DWORD* probe_pid=nullptr) {
    auto exe=self();
    auto command=L"\""+exe+L"\" --worker \""+path+L"\" "+std::to_wstring(port)+L" "+std::to_wstring(int(probe));
    STARTUPINFOEXW start{};
    start.StartupInfo.cb=sandbox ? sizeof(start) : sizeof(STARTUPINFOW);
    SECURITY_CAPABILITIES capabilities{};
    capabilities.AppContainerSid=sandbox;
    SIZE_T bytes=0;
    std::vector<BYTE> buffer;
    if (sandbox) {
        InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
        if (!bytes || bytes>8192) return 101;
        buffer.resize(bytes);
        start.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buffer.data());
        if (!InitializeProcThreadAttributeList(start.lpAttributeList,1,0,&bytes)) return 102;
        if (!UpdateProcThreadAttribute(start.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
                &capabilities,sizeof(capabilities),nullptr,nullptr)) {
            DeleteProcThreadAttributeList(start.lpAttributeList); return 103;
        }
    }
    PROCESS_INFORMATION pi{};
    wchar_t system[MAX_PATH]{};
    const auto syspath=GetSystemDirectoryW(system,MAX_PATH);
    wchar_t win[MAX_PATH]{};
    const auto winlen=GetWindowsDirectoryW(win,MAX_PATH);
    if (!winlen || winlen>=MAX_PATH) return 108;
    wchar_t local[MAX_PATH]{};
    const auto locallen=GetEnvironmentVariableW(L"LOCALAPPDATA",local,MAX_PATH);
    if (!locallen || locallen>=MAX_PATH || locallen<4 || local[1]!=L':' || local[2]!=L'\\') {
        std::puts("INCONCLUSIVE: required local profile directory unavailable");
        return 109;
    }
    // Supply only the documented system root and local profile directory to the
    // synthetic process. An environment entry carries no handle or grant.
    std::wstring minimal_env=L"LOCALAPPDATA=";
    minimal_env+=local;
    minimal_env.push_back(L'\0');
    minimal_env+=L"SystemRoot=";
    minimal_env+=win;
    minimal_env.push_back(L'\0');
    const DWORD options=CREATE_NO_WINDOW|CREATE_SUSPENDED|CREATE_UNICODE_ENVIRONMENT|
        (sandbox ? EXTENDED_STARTUPINFO_PRESENT : 0);
    const BOOL started=syspath>0 && syspath<MAX_PATH && CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,
        options,minimal_env.data(),system,&start.StartupInfo,&pi);
    const DWORD start_error=started ? ERROR_SUCCESS : GetLastError();
    if (sandbox) DeleteProcThreadAttributeList(start.lpAttributeList);
    if (!started) {
        if (sandbox) std::printf("INCONCLUSIVE: restricted CreateProcessW error=%lu\n",static_cast<unsigned long>(start_error));
        return 104;
    }
    if (probe_pid) *probe_pid=pi.dwProcessId;
    Handle process{pi.hProcess}, thread{pi.hThread};
    Handle job;
    if (sandbox) {
        job.id=CreateJobObjectW(nullptr,nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_ACTIVE_PROCESS|JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|
            JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limit.BasicLimitInformation.ActiveProcessLimit=1;
        limit.ProcessMemoryLimit=128u*1024*1024;
        if (!job.id || !SetInformationJobObject(job.id,JobObjectExtendedLimitInformation,&limit,sizeof(limit)) ||
            !AssignProcessToJobObject(job.id,process.id)) { TerminateProcess(process.id,99); return 105; }
    }
    const DWORD previous=ResumeThread(thread.id);
    if (previous!=1) {
        auto error=previous==DWORD(-1) ? GetLastError() : ERROR_SUCCESS;
        std::printf("INCONCLUSIVE: %s resume=%lu error=%lu\n",probe_name(probe),
            static_cast<unsigned long>(previous),static_cast<unsigned long>(error));
        TerminateProcess(process.id,99); return 106;
    }
    const DWORD waited=WaitForSingleObject(process.id,7000);
    if (waited!=WAIT_OBJECT_0) {
        auto error=waited==WAIT_FAILED ? GetLastError() : ERROR_SUCCESS;
        std::printf("INCONCLUSIVE: %s wait=%lu error=%lu\n",probe_name(probe),
            static_cast<unsigned long>(waited),static_cast<unsigned long>(error));
        TerminateProcess(process.id,99); return 110;
    }
    DWORD code=0;
    return GetExitCodeProcess(process.id,&code) ? code : 107;
}
}

int wmain(int argc,wchar_t** argv) {
    if (argc==2 && std::wstring(argv[1])==L"--inert") return 0;
    if (argc==5 && std::wstring(argv[1])==L"--worker") {
        std::wstring p=argv[4];
        if (p.size()!=1 || p[0]<L'0' || p[0]>L'3') return 1;
        return int(worker(argv[2],argv[3],Probe(p[0]-L'0')));
    }
    if (argc!=2) return 1;
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2,2),&wsa)!=0) { std::puts("INCONCLUSIVE: socket setup"); return 1; }
    const auto s=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if (s==INVALID_SOCKET) { std::puts("INCONCLUSIVE: listener socket"); return 1; }
    sockaddr_in address{};
    address.sin_family=AF_INET; address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    int length=sizeof(address);
    if (bind(s,reinterpret_cast<sockaddr*>(&address),sizeof(address))!=0 || listen(s,4)!=0 ||
        getsockname(s,reinterpret_cast<sockaddr*>(&address),&length)!=0) {
        std::puts("INCONCLUSIVE: listener setup"); closesocket(s); WSACleanup(); return 1;
    }
    const Probe probes[]{Probe::token, Probe::file, Probe::loopback, Probe::child};
    for (auto probe:probes) {
        const auto result=trial(argv[1],ntohs(address.sin_port),nullptr,probe);
        if (result!=ordinary_pass) {
            std::printf("INCONCLUSIVE: ordinary %s outcome=%lu error=%lu\n",probe_name(probe),
                        static_cast<unsigned long>(result&0xffff),static_cast<unsigned long>(result>>16));
            closesocket(s); WSACleanup(); return 1;
        }
    }
    std::puts("PASS: ordinary file, loopback and inert-child controls");
    const auto profile=L"APKBridge.Canary."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64());
    PSID sid=nullptr;
    if (FAILED(CreateAppContainerProfile(profile.c_str(),L"APKBridge canary",L"Defensive CI canary",nullptr,0,&sid))) {
        std::puts("INCONCLUSIVE: cannot create ephemeral AppContainer profile");
        closesocket(s); WSACleanup(); return 1;
    }
    bool passed=true;
    for (auto probe:probes) {
        DWORD pid=0;
        const auto result=trial(argv[1],ntohs(address.sin_port),sid,probe,&pid);
        if (probe==Probe::loopback && pid)
            std::printf("AUDIT CORRELATION: pid=%lu port=%u\n",static_cast<unsigned long>(pid),unsigned(ntohs(address.sin_port)));
        const auto expected=probe==Probe::token ? token_confirmed : denied;
        const auto outcome=result&0xffff;
        std::printf("%s: restricted %s outcome=%lu error=%lu\n",outcome==expected?"PASS":"FAIL OR INCONCLUSIVE",
                    probe_name(probe),static_cast<unsigned long>(outcome),static_cast<unsigned long>(result>>16));
        if (outcome!=expected) passed=false;
        if (probe==Probe::token && !passed) break;
    }
    const auto cleanup=DeleteAppContainerProfile(profile.c_str());
    FreeSid(sid); closesocket(s); WSACleanup();
    std::printf("PROFILE CLEANUP: %s\n",SUCCEEDED(cleanup)?"ok":"failed");
    if (!passed || FAILED(cleanup)) return 1;
    return 0;
}
