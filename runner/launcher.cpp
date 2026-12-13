#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include "engine.hpp"
#include "inspection.hpp"
#include "diagnostics.hpp"
#include <algorithm>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr wchar_t class_name[]=L"APKBridgeLibraryP0";
constexpr wchar_t key_path[]=L"Software\\APKBridge\\P0";
constexpr wchar_t list_value[]=L"SavedApkPaths";
constexpr size_t limit=64, max_chars=1u<<18;
enum : int { list_id=100, add_id, open_id, remove_id, inspect_id };
using Paths=std::vector<std::wstring>;
struct State {
    Paths paths;
    HWND list=nullptr, open=nullptr, remove=nullptr, status=nullptr;
    std::map<std::wstring,p0::Inspection::Code> inspected;
};
void warn(HWND hwnd,const wchar_t* body) {
    MessageBoxW(hwnd,body,L"APKBridge P0",MB_OK|MB_ICONWARNING);
}

Paths restore() {
    DWORD bytes=0;
    auto rc=RegGetValueW(HKEY_CURRENT_USER,key_path,list_value,RRF_RT_REG_MULTI_SZ,nullptr,nullptr,&bytes);
    if (rc==ERROR_FILE_NOT_FOUND || rc==ERROR_PATH_NOT_FOUND) return {};
    if (rc!=ERROR_SUCCESS || bytes<2*sizeof(wchar_t) || bytes>max_chars*sizeof(wchar_t) || bytes%sizeof(wchar_t))
        throw std::runtime_error("Cannot read the saved APK list.");
    std::vector<wchar_t> text(bytes/sizeof(wchar_t));
    rc=RegGetValueW(HKEY_CURRENT_USER,key_path,list_value,RRF_RT_REG_MULTI_SZ,nullptr,text.data(),&bytes);
    if (rc!=ERROR_SUCCESS) throw std::runtime_error("Cannot read the saved APK list.");
    Paths result;
    size_t i=0;
    while (i<text.size() && text[i]) {
        const auto end=std::find(text.begin()+i,text.end(),L'\0');
        if (end==text.end() || result.size()>=limit) throw std::runtime_error("Invalid saved APK list.");
        std::wstring path(text.begin()+i,end);
        if (!std::filesystem::path(path).is_absolute() || path.find(L'\"')!=std::wstring::npos)
            throw std::runtime_error("Invalid saved APK path.");
        result.push_back(std::move(path));
        i=size_t(end-text.begin())+1;
    }
    return result;
}

void store(const Paths& paths) {
    std::vector<wchar_t> data;
    for (const auto& path:paths) {
        data.insert(data.end(),path.begin(),path.end());
        data.push_back(0);
    }
    data.push_back(0);
    if (paths.empty()) data.push_back(0);
    if (data.size()>max_chars) throw std::runtime_error("Saved paths are too long.");
    HKEY key=nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,key_path,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)
        throw std::runtime_error("Cannot save the APK list for this Windows user.");
    const auto rc=RegSetValueExW(key,list_value,0,REG_MULTI_SZ,reinterpret_cast<const BYTE*>(data.data()),DWORD(data.size()*sizeof(wchar_t)));
    RegCloseKey(key);
    if (rc!=ERROR_SUCCESS) throw std::runtime_error("Cannot save the APK list for this Windows user.");
}

std::filesystem::path launcher_folder() {
    std::vector<wchar_t> self(32768);
    const auto len=GetModuleFileNameW(nullptr,self.data(),DWORD(self.size()));
    if (!len || len>=self.size()) throw std::runtime_error("Cannot find the launcher folder.");
    return std::filesystem::path(self.data()).parent_path();
}

std::wstring choose(HWND hwnd) {
    std::vector<wchar_t> path(32768);
    const auto sample_folder=launcher_folder()/L"fixtures";
    OPENFILENAMEW dialog{};
    dialog.lStructSize=sizeof(dialog);
    dialog.hwndOwner=hwnd;
    dialog.lpstrFilter=L"Android APK files (*.apk)\0*.apk\0\0";
    dialog.lpstrFile=path.data();
    dialog.nMaxFile=DWORD(path.size());
    if (std::filesystem::is_directory(sample_folder)) dialog.lpstrInitialDir=sample_folder.c_str();
    dialog.lpstrTitle=L"Choose an APK";
    dialog.Flags=OFN_EXPLORER|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&dialog)) return path.data();
    if (CommDlgExtendedError()) throw std::runtime_error("Cannot open the Windows file picker.");
    return {};
}

void show_inspection(HWND hwnd,const std::wstring& path,const p0::Inspection& info) {
    using Code=p0::Inspection;
    const auto log=p0::inspection_code(info.code);
    const bool logged=diagnostic::write(diagnostic::File::debug,log);
    std::wstring text=L"Static inspection only. No code was run.\n\n";
    switch (info.code) {
    case Code::approved: text+=L"This file matches an approved fixture for this build."; break;
    case Code::other_zip: text+=L"ZIP header found. This file does not match this build's approved fixtures. It may be from a different build or may be an unrelated file. No compatibility conclusion was made."; break;
    case Code::not_zip: text+=L"No ZIP local header was found. This is not an approved fixture."; break;
    case Code::too_large: text+=L"Inspection is limited to files of 32 MiB or less. This file was not examined."; break;
    case Code::unreadable: text+=L"Cannot read this local regular file. Network paths, linked locations and offline files are not inspected."; break;
    }
    if (!info.sha256.empty()) {
        text+=L"\n\nSize: "+std::to_wstring(info.bytes)+L" bytes\nSHA-256: "+std::wstring(info.sha256.begin(),info.sha256.end());
    }
    if (!path.empty() && info.code==Code::other_zip)
        text+=L"\n\nTo run a fixture, select it from this ZIP's fixtures folder.";
    if (!logged) text+=L"\n\nCould not write debug.log in the launcher folder.";
    MessageBoxW(hwnd,text.c_str(),L"APK inspection",MB_OK|MB_ICONINFORMATION);
}

void launch(const std::wstring& path,bool inspected=false) {
    if (!std::filesystem::path(path).is_absolute() || path.find(L'\"')!=std::wstring::npos || path.back()==L'\\')
        throw std::runtime_error("Invalid APK path.");
    // Report errors before adding the entry. The runner independently rechecks admission.
    if (!inspected && p0::inspect(path).code!=p0::Inspection::approved) throw std::runtime_error("unapproved APK SHA-256");
    p0::Engine probe(path);
    diagnostic::write(diagnostic::File::debug,"approved fixture passed loader admission");
    auto runner=launcher_folder()/L"apkbridge.exe";
    if (!std::filesystem::is_regular_file(runner)) throw std::runtime_error("The APK runner is missing. Extract the entire bundle again.");
    auto cmd=L"\""+runner.wstring()+L"\" \""+path+L"\" --gui-child";
    STARTUPINFOW si{}; si.cb=sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(runner.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi))
        throw std::runtime_error("Windows could not start the APK runner.");
    diagnostic::write(diagnostic::File::debug,"runner process started");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

int selected(const State& s) { return int(SendMessageW(s.list,LB_GETCURSEL,0,0)); }
bool can_run(const State& s,size_t i) {
    auto it=s.inspected.find(s.paths.at(i));
    return it!=s.inspected.end() && it->second==p0::Inspection::approved;
}
void buttons(const State& s) {
    const auto i=selected(s);
    const bool valid=i>=0 && size_t(i)<s.paths.size();
    EnableWindow(s.open,valid && can_run(s,size_t(i)));
    EnableWindow(s.remove,valid);
}
void redraw(const State& s,int selection=-1) {
    SendMessageW(s.list,LB_RESETCONTENT,0,0);
    int extent=0;
    for (const auto& path:s.paths) {
        auto mode=s.inspected.find(path);
        const wchar_t* status=mode==s.inspected.end() ? L"Select to check" :
            mode->second==p0::Inspection::approved ? L"Runnable fixture" : L"Inspect only";
        std::wstring row=std::filesystem::path(path).filename().wstring()+L"  |  "+status;
        SendMessageW(s.list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(row.c_str()));
        extent=std::max(extent,int(row.size())*8);
    }
    SendMessageW(s.list,LB_SETHORIZONTALEXTENT,extent,0);
    SendMessageW(s.list,LB_SETCURSEL,selection,0);
    buttons(s);
}

HWND control(HWND parent,const wchar_t* kind,const wchar_t* text,DWORD flags,int id,int x,int y,int w,int h) {
    HWND out=CreateWindowExW(0,kind,text,WS_CHILD|WS_VISIBLE|flags,x,y,w,h,parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
    if (!out) throw std::runtime_error("Cannot create launcher controls.");
    SendMessageW(out,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
    return out;
}

LRESULT CALLBACK dispatch(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_NCCREATE) {
        const auto* info=reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(info->lpCreateParams));
    }
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (!s) return DefWindowProcW(hwnd,msg,w,l);
    try {
        if (msg==WM_CREATE) {
            control(hwnd,L"STATIC",L"APKBridge P0  |  Saved APKs",SS_LEFT,0,16,16,610,22);
            control(hwnd,L"STATIC",L"Run bundled fixtures only. Inspect APK does not execute an app.",SS_LEFT,0,16,43,610,20);
            s->list=control(hwnd,L"LISTBOX",L"",WS_BORDER|WS_VSCROLL|WS_HSCROLL|LBS_NOTIFY|WS_TABSTOP,list_id,16,74,588,184);
            control(hwnd,L"BUTTON",L"Add APK...",BS_PUSHBUTTON|WS_TABSTOP,add_id,16,270,122,34);
            s->open=control(hwnd,L"BUTTON",L"Open",BS_PUSHBUTTON|WS_TABSTOP,open_id,150,270,106,34);
            s->remove=control(hwnd,L"BUTTON",L"Remove",BS_PUSHBUTTON|WS_TABSTOP,remove_id,268,270,106,34);
            control(hwnd,L"BUTTON",L"Inspect APK...",BS_PUSHBUTTON|WS_TABSTOP,inspect_id,386,270,130,34);
            s->status=control(hwnd,L"STATIC",L"Select any local APK to inspect it.",SS_LEFT,0,16,316,588,20);
            redraw(*s);
            return 0;
        }
        if (msg==WM_COMMAND) {
            const int id=LOWORD(w), notification=HIWORD(w), i=selected(*s);
            if (id==list_id && notification==LBN_SELCHANGE) {
                if (i>=0 && size_t(i)<s->paths.size() && !s->inspected.contains(s->paths[size_t(i)])) {
                    auto status=p0::inspect(s->paths[size_t(i)]).code;
                    s->inspected[s->paths[size_t(i)]]=status;
                    redraw(*s,i);
                } else buttons(*s);
                return 0;
            }
            const bool valid=i>=0 && size_t(i)<s->paths.size();
            if (id==inspect_id && notification==BN_CLICKED) {
                auto path=choose(hwnd);
                if (!path.empty()) show_inspection(hwnd,path,p0::inspect(path));
                return 0;
            }
            if (id==add_id && notification==BN_CLICKED) {
                auto path=choose(hwnd);
                if (path.empty()) return 0;
                auto info=p0::inspect(path);
                const bool logged=diagnostic::write(diagnostic::File::debug,p0::inspection_code(info.code));
                auto same=std::find_if(s->paths.begin(),s->paths.end(),[&](const auto& item) {
                    return CompareStringOrdinal(item.c_str(),-1,path.c_str(),-1,TRUE)==CSTR_EQUAL;
                });
                size_t index=size_t(same-s->paths.begin());
                if (same==s->paths.end()) {
                    if (s->paths.size()>=limit) throw std::runtime_error("The list is full. Remove an entry before adding another.");
                    Paths added=s->paths;
                    added.push_back(path);
                    store(added);
                    s->paths=std::move(added);
                }
                s->inspected[s->paths[index]]=info.code;
                redraw(*s,int(index));
                if (info.code==p0::Inspection::approved) {
                    SetWindowTextW(s->status,logged ? L"Starting the approved fixture..." : L"Starting fixture; debug.log unavailable.");
                    launch(path,true);
                } else {
                    SetWindowTextW(s->status,logged ? L"Added for inspection only. No code ran. See debug.log." :
                         L"Added for inspection only. No code ran; debug.log unavailable.");
                }
                return 0;
            }
            if (valid && can_run(*s,size_t(i)) && ((id==open_id && notification==BN_CLICKED) || (id==list_id && notification==LBN_DBLCLK))) {
                const auto& path=s->paths[size_t(i)];
                const auto info=p0::inspect(path);
                if (info.code!=p0::Inspection::approved) {
                    s->inspected[path]=info.code;
                    redraw(*s,i);
                    diagnostic::write(diagnostic::File::debug,p0::inspection_code(info.code));
                    SetWindowTextW(s->status,L"File changed or moved. No code ran; see debug.log.");
                    return 0;
                }
                launch(path,true);
                return 0;
            }
            if (valid && id==remove_id && notification==BN_CLICKED) {
                Paths edited=s->paths;
                s->inspected.erase(edited[size_t(i)]);
                edited.erase(edited.begin()+i);
                store(edited);
                s->paths=std::move(edited);
                redraw(*s);
                return 0;
            }
        }
        if (msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
    } catch (const std::exception& e) {
        const std::string_view what=e.what();
        if (what=="unapproved APK SHA-256" || what=="unapproved APK size") {
            diagnostic::write(diagnostic::File::debug,"execution blocked: fixture not admitted");
            warn(hwnd,L"The file no longer matches an approved fixture. Choose a sample from this bundle.");
        } else if (what.starts_with("unsupported ")) {
            diagnostic::write(diagnostic::File::debug,"approved fixture blocked: unsupported runtime feature");
            warn(hwnd,L"The fixture is approved, but it requests a feature this runner does not support.");
        }
        else if (std::string_view(e.what())=="cannot open fixture APK")
            warn(hwnd,L"The APK could not be opened. If it moved, remove this entry and add it from its new location.");
        else {
            diagnostic::write(diagnostic::File::debug,"launcher operation failed; launcher recovered");
            const std::string message=e.what();
            warn(hwnd,std::wstring(message.begin(),message.end()).c_str());
        }
        return msg==WM_CREATE ? -1 : 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show) {
    HANDLE one=CreateMutexW(nullptr,FALSE,L"Local\\APKBridge.P0.Launcher");
    if (!one) { warn(nullptr,L"The launcher could not start."); return 1; }
    if (GetLastError()==ERROR_ALREADY_EXISTS) {
        auto hwnd=FindWindowW(class_name,nullptr);
        if (hwnd) { ShowWindow(hwnd,SW_RESTORE); SetForegroundWindow(hwnd); }
        CloseHandle(one);
        return 0;
    }
    diagnostic::enable();
    const bool logging=diagnostic::write(diagnostic::File::debug,"launcher opened");
    State state;
    try { state.paths=restore(); }
    catch (const std::exception&) {
        warn(nullptr,L"The saved list could not be opened. It has not been changed.");
        CloseHandle(one);
        return 1;
    }
    WNDCLASSW cls{};
    cls.lpfnWndProc=dispatch;
    cls.hInstance=instance;
    cls.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    cls.hbrBackground=reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_WINDOW+1));
    cls.lpszClassName=class_name;
    if (!RegisterClassW(&cls)) { warn(nullptr,L"Cannot register the launcher window."); CloseHandle(one); return 1; }
    HWND hwnd=CreateWindowExW(0,class_name,L"APKBridge Launcher",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,
        CW_USEDEFAULT,CW_USEDEFAULT,632,387,nullptr,nullptr,instance,&state);
    if (!hwnd) { CloseHandle(one); return 1; }
    ShowWindow(hwnd,show);
    if (!logging) warn(hwnd,L"Cannot write logs in this launcher folder. The app can still run. To keep logs, extract the entire ZIP to a writable local folder.");
    MSG event{};
    BOOL rc;
    while ((rc=GetMessageW(&event,nullptr,0,0))>0) {
        TranslateMessage(&event);
        DispatchMessageW(&event);
    }
    CloseHandle(one);
    return rc==0 ? int(event.wParam) : 1;
}
