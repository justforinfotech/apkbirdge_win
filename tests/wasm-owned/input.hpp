#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <array>
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace owned_input {
inline constexpr DWORD dex_cap=262144;
enum class Status { ok, io, unsupported, dex_limit };
struct File { HANDLE h; ~File(){if(h!=INVALID_HANDLE_VALUE) CloseHandle(h);} };
inline Status read(const std::wstring& p,std::vector<uint8_t>& dex) {
    dex.clear();
    if (p.size()<4 || p[1]!=L':' || p[2]!=L'\\' || p.find(L':',2)!=std::wstring::npos) return Status::io;
    const auto drive=GetDriveTypeW(p.substr(0,3).c_str());
    if (drive!=DRIVE_FIXED && drive!=DRIVE_REMOVABLE && drive!=DRIVE_RAMDISK) return Status::io;
    for (size_t end=3;;) {
        const size_t next=p.find(L'\\',end);
        const auto part=p.substr(end,next==std::wstring::npos ? next : next-end);
        if (part.empty() || part==L"." || part==L".." || part.back()==L'.' || part.back()==L' ') return Status::io;
        const auto attr=GetFileAttributesW(p.substr(0,next).c_str());
        if (attr==INVALID_FILE_ATTRIBUTES || (attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE))) return Status::io;
        if(next==std::wstring::npos) break;
        end=next+1;
    }
    File f{CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                       FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr)};
    BY_HANDLE_FILE_INFORMATION info{};
    if(f.h==INVALID_HANDLE_VALUE || GetFileType(f.h)!=FILE_TYPE_DISK || !GetFileInformationByHandle(f.h,&info) ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|FILE_ATTRIBUTE_DIRECTORY))) return Status::io;
    const auto size=(uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
    if(!size) return Status::io;
    std::array<uint8_t,41> zip{};
    const auto read_exact=[&](void* to,DWORD count) {
        DWORD got=0;
        return ReadFile(f.h,to,count,&got,nullptr) && got==count;
    };
    if(size<zip.size()) return Status::unsupported;
    if(!read_exact(zip.data(),DWORD(zip.size()))) return Status::io;
    const auto get=[&](unsigned at,unsigned len) {
        uint32_t v=0;
        for(unsigned i=0;i<len;++i) v|=uint32_t(zip[at+i])<<(8*i);
        return v;
    };
    // Preserve the original stored-first-entry contract. No decompression,
    // scanning, or allocation based on total APK size. Read from one handle.
    constexpr char name[]="classes.dex";
    if(get(0,4)!=0x04034b50 || get(6,2)!=0 || get(8,2)!=0 || get(26,2)!=11 ||
       !std::equal(zip.begin()+30,zip.end(),name)) return Status::unsupported;
    const auto length=get(18,4);
    const uint32_t offset=uint32_t(zip.size())+get(28,2);
    if(length!=get(22,4) || length<112 || offset>size || length>size-offset) return Status::unsupported;
    if(length>dex_cap) return Status::dex_limit;
    LARGE_INTEGER where{};
    where.QuadPart=offset;
    if(!SetFilePointerEx(f.h,where,nullptr,FILE_BEGIN)) return Status::io;
    dex.resize(length);
    if(!read_exact(dex.data(),length)) { dex.clear(); return Status::io; }
    return Status::ok;
}
}
