#include "inspection.hpp"
#include "approved_fixtures.hpp"
#include "sha256.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fstream>
#endif

namespace p0 {
const char* inspection_code(Inspection::Code code) {
    switch(code) {
    case Inspection::approved: return "approved fixture";
    case Inspection::other_zip: return "ZIP header present; not an approved fixture";
    case Inspection::not_zip: return "no local ZIP header";
    case Inspection::too_large: return "inspection size limit reached";
    case Inspection::unreadable: return "local regular file unavailable";
    }
    return "unknown inspection status";
}
Inspection inspect(const std::filesystem::path& path) {
    constexpr size_t cap=32u*1024*1024;
    size_t size=0;
#ifdef _WIN32
    // Permit a local drive path only, without following junctions or symlinks.
    // Do not open UNC, mapped network, device or alternate stream paths.
    auto s=path.native();
    if (s.size()<4 || !((s[0]>=L'A' && s[0]<=L'Z') || (s[0]>=L'a' && s[0]<=L'z')) ||
        s[1]!=L':' || s[2]!=L'\\' || s.find(L':',2)!=std::wstring::npos)
        return {Inspection::unreadable,0,{}};
    auto root=s.substr(0,3);
    auto kind=GetDriveTypeW(root.c_str());
    if (kind!=DRIVE_FIXED && kind!=DRIVE_REMOVABLE && kind!=DRIVE_RAMDISK)
        return {Inspection::unreadable,0,{}};
    for (size_t end=3;;) {
        const auto next=s.find(L'\\',end);
        const auto name=s.substr(end,next==std::wstring::npos ? next : next-end);
        if (name.empty() || name==L"." || name==L".." || name.back()==L'.' || name.back()==L' ')
            return {Inspection::unreadable,0,{}};
        const auto part=s.substr(0,next);
        const auto attr=GetFileAttributesW(part.c_str());
        if (attr==INVALID_FILE_ATTRIBUTES || (attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE)))
            return {Inspection::unreadable,0,{}};
        if (next==std::wstring::npos) break;
        end=next+1;
    }
    struct Handle {HANDLE h; ~Handle(){if(h!=INVALID_HANDLE_VALUE) CloseHandle(h);}} f{
        CreateFileW(s.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                    FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr)};
    BY_HANDLE_FILE_INFORMATION details{};
    if (f.h==INVALID_HANDLE_VALUE || GetFileType(f.h)!=FILE_TYPE_DISK || !GetFileInformationByHandle(f.h,&details) ||
        (details.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_OFFLINE)))
        return {Inspection::unreadable,0,{}};
    if (details.nFileSizeHigh || details.nFileSizeLow>cap) return {Inspection::too_large,0,{}};
    size=details.nFileSizeLow;
    std::vector<uint8_t> data(size);
    DWORD got=0;
    if (size && (!ReadFile(f.h,data.data(),DWORD(size),&got,nullptr) || got!=size))
        return {Inspection::unreadable,0,{}};
#else
    std::error_code ec;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path,ec))) return {Inspection::unreadable,0,{}};
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    auto length=f.tellg();
    if (length<0) return {Inspection::unreadable,0,{}};
    if (length>std::streamoff(cap)) return {Inspection::too_large,0,{}};
    size=size_t(length);
    std::vector<uint8_t> data(size);
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(data.data()),std::streamsize(size))) return {Inspection::unreadable,0,{}};
#endif
    constexpr std::array<uint8_t,4> magic{0x50,0x4b,0x03,0x04};
    const bool zip=size>=magic.size() && std::equal(magic.begin(),magic.end(),data.begin());
    const auto digest=::sha256(std::move(data));
    const auto approved=zip && std::any_of(std::begin(kApprovedFixtures),std::end(kApprovedFixtures),
        [&](const auto& row){return row.sha256==digest;});
    return {approved ? Inspection::approved : zip ? Inspection::other_zip : Inspection::not_zip,size,digest};
}
}
