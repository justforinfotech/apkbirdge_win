#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include "engine.hpp"
#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr wchar_t class_name[]=L"APKBridgeLibraryP0";
constexpr wchar_t key_path[]=L"Software\\APKBridge\\P0";
constexpr wchar_t list_value[]=L"SavedApkPaths";
constexpr size_t limit=64, max_chars=1u<<18;
enum : int { list_id=100, add_id, open_id, remove_id };
using Paths=std::vector<std::wstring>;
struct State {
    Paths paths;
    HWND list=nullptr, open=nullptr, remove=nullptr;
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
    dialog.lpstrTitle=L"Choose a supported APK";
    dialog.Flags=OFN_EXPLORER|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&dialog)) return path.data();
    if (CommDlgExtendedError()) throw std::runtime_error("Cannot open the Windows file picker.");
    return {};
}

void launch(const std::wstring& path) {
    if (!std::filesystem::path(path).is_absolute() || path.find(L'\"')!=std::wstring::npos || path.back()==L'\\')
        throw std::runtime_error("Invalid APK path.");
    // Report errors before adding the entry. The runner independently rechecks admission.
    p0::Engine probe(path);
    auto runner=launcher_folder()/L"apkbridge.exe";
    if (!std::filesystem::is_regular_file(runner)) throw std::runtime_error("The APK runner is missing. Extract the entire bundle again.");
    auto cmd=L"\""+runner.wstring()+L"\" \""+path+L"\" --gui-child";
    STARTUPINFOW si{}; si.cb=sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(runner.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi))
        throw std::runtime_error("Windows could not start the APK runner.");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

int selected(const State& s) { return int(SendMessageW(s.list,LB_GETCURSEL,0,0)); }
void buttons(const State& s) {
    const auto i=selected(s);
    const BOOL valid=i>=0 && size_t(i)<s.paths.size();
    EnableWindow(s.open,valid);
    EnableWindow(s.remove,valid);
}
void redraw(const State& s,int selection=-1) {
    SendMessageW(s.list,LB_RESETCONTENT,0,0);
    int extent=0;
    for (const auto& path:s.paths) {
        std::wstring row=std::filesystem::path(path).filename().wstring()+L"   |   "+path;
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
            control(hwnd,L"STATIC",L"Supports the bundled test APKs only. Files stay in their original folder.",SS_LEFT,0,16,43,610,20);
            s->list=control(hwnd,L"LISTBOX",L"",WS_BORDER|WS_VSCROLL|WS_HSCROLL|LBS_NOTIFY|WS_TABSTOP,list_id,16,74,588,184);
            control(hwnd,L"BUTTON",L"Add APK...",BS_PUSHBUTTON|WS_TABSTOP,add_id,16,270,122,34);
            s->open=control(hwnd,L"BUTTON",L"Open",BS_PUSHBUTTON|WS_TABSTOP,open_id,150,270,106,34);
            s->remove=control(hwnd,L"BUTTON",L"Remove",BS_PUSHBUTTON|WS_TABSTOP,remove_id,268,270,106,34);
            redraw(*s);
            return 0;
        }
        if (msg==WM_COMMAND) {
            const int id=LOWORD(w), notification=HIWORD(w), i=selected(*s);
            if (id==list_id && notification==LBN_SELCHANGE) { buttons(*s); return 0; }
            const bool valid=i>=0 && size_t(i)<s->paths.size();
            if (id==add_id && notification==BN_CLICKED) {
                auto path=choose(hwnd);
                if (path.empty()) return 0;
                auto same=std::find_if(s->paths.begin(),s->paths.end(),[&](const auto& item) {
                    return CompareStringOrdinal(item.c_str(),-1,path.c_str(),-1,TRUE)==CSTR_EQUAL;
                });
                if (same!=s->paths.end()) {
                    launch(*same);
                    redraw(*s,int(same-s->paths.begin()));
                } else {
                    if (s->paths.size()>=limit) throw std::runtime_error("The list is full. Remove an entry before adding another.");
                    Paths added=s->paths;
                    added.push_back(path);
                    launch(path);
                    try { store(added); }
                    catch (const std::exception&) { throw std::runtime_error("The APK opened but could not be saved in the list."); }
                    s->paths=std::move(added);
                    redraw(*s,int(s->paths.size())-1);
                }
                return 0;
            }
            if (valid && ((id==open_id && notification==BN_CLICKED) || (id==list_id && notification==LBN_DBLCLK))) {
                launch(s->paths[size_t(i)]);
                return 0;
            }
            if (valid && id==remove_id && notification==BN_CLICKED) {
                Paths edited=s->paths;
                edited.erase(edited.begin()+i);
                store(edited);
                s->paths=std::move(edited);
                redraw(*s);
                return 0;
            }
        }
        if (msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
    } catch (const std::exception& e) {
        if (std::string_view(e.what())=="unapproved APK SHA-256" || std::string_view(e.what())=="unapproved APK size")
            warn(hwnd,L"This APK is not supported. Choose an unchanged APK from the bundled fixtures folder.");
        else if (std::string_view(e.what())=="cannot open fixture APK")
            warn(hwnd,L"The APK could not be opened. If it moved, remove this entry and add it from its new location.");
        else {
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
        CW_USEDEFAULT,CW_USEDEFAULT,632,358,nullptr,nullptr,instance,&state);
    if (!hwnd) { CloseHandle(one); return 1; }
    ShowWindow(hwnd,show);
    MSG event{};
    BOOL rc;
    while ((rc=GetMessageW(&event,nullptr,0,0))>0) {
        TranslateMessage(&event);
        DispatchMessageW(&event);
    }
    CloseHandle(one);
    return rc==0 ? int(event.wParam) : 1;
}
