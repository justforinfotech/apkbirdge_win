#include "diagnostics.hpp"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace diagnostic {
namespace {
bool on=false;
constexpr LONGLONG cap=128*1024;
LONG WINAPI capture(EXCEPTION_POINTERS*) {
    write(File::crash,"unhandled Windows exception; process terminating");
    return EXCEPTION_CONTINUE_SEARCH;
}
}
bool write(File file,const char* event) noexcept {
    if (!on) return true;
    wchar_t path[32768];
    const auto n=GetModuleFileNameW(nullptr,path,DWORD(sizeof(path)/sizeof(*path)));
    if (!n || n>=32750) return false;
    auto* slash=std::wcsrchr(path,L'\\');
    if (!slash || (path[1]!=L':' || path[2]!=L'\\')) return false;
    const wchar_t root[]{path[0],L':',L'\\',0};
    const auto drive=GetDriveTypeW(root);
    if (drive!=DRIVE_FIXED && drive!=DRIVE_REMOVABLE && drive!=DRIVE_RAMDISK) return false;
    for (auto* pos=path+3; pos<slash; ++pos) if (*pos==L'\\') {
        *pos=0;
        DWORD attr=GetFileAttributesW(path);
        *pos=L'\\';
        if (attr==INVALID_FILE_ATTRIBUTES || (attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE))) return false;
    }
    *slash=0;
    DWORD attr=GetFileAttributesW(path);
    *slash=L'\\';
    if (slash!=path+2 && (attr==INVALID_FILE_ATTRIBUTES || (attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE)))) return false;
    const wchar_t* logname=file==File::crash ? L"crash.log" : L"debug.log";
    std::wmemcpy(slash+1,logname,std::wcslen(logname)+1);
    if (std::strlen(event)>200) return false;
    char line[300];
    SYSTEMTIME now{}; GetSystemTime(&now);
    auto length=std::snprintf(line,sizeof(line),"%04u-%02u-%02uT%02u:%02u:%02uZ pid=%lu %s\r\n",
        unsigned(now.wYear),unsigned(now.wMonth),unsigned(now.wDay),unsigned(now.wHour),unsigned(now.wMinute),
        unsigned(now.wSecond),static_cast<unsigned long>(GetCurrentProcessId()),event);
    if (length<1 || size_t(length)>=sizeof(line)) return false;
    HANDLE h=INVALID_HANDLE_VALUE;
    for (int i=0;i<4;++i) {
        h=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (h!=INVALID_HANDLE_VALUE) break;
        if (GetLastError()!=ERROR_SHARING_VIOLATION) return false;
        Sleep(8);
    }
    if (h==INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{}, bookmark{};
    BY_HANDLE_FILE_INFORMATION meta{};
    bool ok=GetFileType(h)==FILE_TYPE_DISK && GetFileInformationByHandle(h,&meta) && meta.nNumberOfLinks==1 &&
        !(meta.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_OFFLINE)) && GetFileSizeEx(h,&size);
    if (ok && size.QuadPart+length>cap) ok=SetFilePointerEx(h,bookmark,nullptr,FILE_BEGIN) && SetEndOfFile(h);
    DWORD written=0;
    ok=ok && SetFilePointerEx(h,bookmark,nullptr,FILE_END) && WriteFile(h,line,DWORD(length),&written,nullptr) && written==DWORD(length);
    CloseHandle(h);
    return ok;
}
void enable() noexcept { on=true; SetUnhandledExceptionFilter(capture); }
bool active() noexcept { return on; }
void failure(const char* where) noexcept { write(File::crash,where); }
}
