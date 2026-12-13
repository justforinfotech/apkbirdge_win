// Experimental GUI for a single owned DEX integer-method contract.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <cstdint>
#include <string>
#include <vector>
#include "input.hpp"

int run_owned_dex(const std::vector<uint8_t>& data,int seed,int kind,std::string* output_text);
namespace {
constexpr wchar_t klass[]=L"APKBridgeOwnedWasm";
constexpr int open_id=100, step_id=101, reset_id=102;
struct State { HWND status=nullptr, value=nullptr, step=nullptr, reset=nullptr; std::vector<uint8_t> bytes; int current=0, initial=0; };
void text(HWND target,const wchar_t* s) { SetWindowTextW(target,s); }
std::wstring choose(HWND hwnd) {
    std::wstring path(32767,L'\0');
    OPENFILENAMEW form{};
    form.lStructSize=sizeof(form); form.hwndOwner=hwnd;
    form.lpstrFilter=L"Owned test APK (*.apk)\0*.apk\0\0";
    form.lpstrFile=path.data(); form.nMaxFile=DWORD(path.size());
    form.lpstrTitle=L"Select an APK you built for this test";
    form.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
    if (!GetOpenFileNameW(&form)) return {};
    path.resize(std::char_traits<wchar_t>::length(path.c_str()));
    return path;
}
HWND ui(HWND hwnd,const wchar_t* klass_name,const wchar_t* label,DWORD flags,int id,int x,int y,int w,int h) {
    auto child=CreateWindowExW(0,klass_name,label,WS_CHILD|WS_VISIBLE|flags,x,y,w,h,hwnd,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
    if (child) SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
    return child;
}
bool select_owned(State& s,const std::wstring& path) {
    s.bytes.clear();
    EnableWindow(s.step,FALSE); EnableWindow(s.reset,FALSE);
    text(s.value,L"Counter: 0");
    SetWindowTextW(GetParent(s.value),L"APKBridge owned DEX preview");
    text(s.step,L"Run next step");
    std::vector<uint8_t> bytes;
    switch (owned_input::read(path,bytes)) {
    case owned_input::Status::ok: break;
    case owned_input::Status::io:
        text(s.status,L"Cannot read the local file. Check its path and access."); return false;
    case owned_input::Status::dex_limit:
        text(s.status,L"Stored classes.dex exceeds 256 KiB. No total APK size limit."); return false;
    case owned_input::Status::unsupported:
        text(s.status,L"Expected a stored classes.dex first entry. No app launched."); return false;
    }
    std::string title, button;
    const int start=run_owned_dex(bytes,0,1,nullptr);
    if (start<0 || run_owned_dex(bytes,start,0,nullptr)<0 ||
        run_owned_dex(bytes,0,2,&title)<=0 || run_owned_dex(bytes,0,3,&button)<=0) {
        text(s.status,L"Not supported by this narrow DEX preview. No app launched."); return false;
    }
    s.bytes=std::move(bytes); s.current=s.initial=start;
    SetWindowTextW(GetParent(s.value),std::wstring(title.begin(),title.end()).c_str());
    text(s.step,std::wstring(button.begin(),button.end()).c_str());
    text(s.value,(L"Counter: "+std::to_wstring(start)).c_str());
    EnableWindow(s.step,TRUE); EnableWindow(s.reset,TRUE);
    text(s.status,L"Owned DEX UI and state loaded.");
    return true;
}
LRESULT CALLBACK message(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_NCCREATE) {
        const auto* creation=reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(creation->lpCreateParams));
    }
    auto* state=reinterpret_cast<State*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (!state) return DefWindowProcW(hwnd,msg,w,l);
    try {
        if (msg==WM_CREATE) {
            ui(hwnd,L"STATIC",L"Owned counter experiment | reads DEX UI and counter state",0,0,16,16,475,24);
            ui(hwnd,L"STATIC",L"No full Android app, Activity, Android UI, or third-party support.",0,0,16,43,475,24);
            if (!ui(hwnd,L"BUTTON",L"Choose owned APK...",BS_PUSHBUTTON,open_id,16,82,160,31)) return -1;
            state->step=ui(hwnd,L"BUTTON",L"Run next step",BS_PUSHBUTTON,step_id,188,82,134,31);
            state->reset=ui(hwnd,L"BUTTON",L"Reset",BS_PUSHBUTTON,reset_id,334,82,105,31);
            state->value=ui(hwnd,L"STATIC",L"Counter: 0",0,0,16,126,475,23);
            state->status=ui(hwnd,L"STATIC",L"Choose one of the included original test APKs.",0,0,16,154,475,46);
            if(!state->step || !state->reset || !state->value || !state->status) return -1;
            EnableWindow(state->step,FALSE); EnableWindow(state->reset,FALSE);
            return 0;
        }
        if (msg==WM_COMMAND && HIWORD(w)==BN_CLICKED && l) {
            if (LOWORD(w)==open_id) {
                const auto path=choose(hwnd);
                if (path.empty()) return 0;
                select_owned(*state,path);
                return 0;
            }
            if (LOWORD(w)==step_id && reinterpret_cast<HWND>(l)==state->step && !state->bytes.empty()) {
                const int next=run_owned_dex(state->bytes,state->current,0,nullptr);
                if (next<0) { text(state->status,L"The bounded worker stopped."); EnableWindow(state->step,FALSE); return 0; }
                state->current=next;
                text(state->value,(L"Counter: "+std::to_wstring(next)).c_str());
                return 0;
            }
            if (LOWORD(w)==reset_id && reinterpret_cast<HWND>(l)==state->reset && !state->bytes.empty()) {
                state->current=state->initial;
                text(state->value,(L"Counter: "+std::to_wstring(state->initial)).c_str()); text(state->status,L"Reset. Owned DEX method ready.");
                EnableWindow(state->step,TRUE);
                return 0;
            }
        }
        if(msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
    } catch(...) {
        if (msg==WM_CREATE) return -1;
        if (state->status) text(state->status,L"The preview stopped without running the app.");
        if (state->step) EnableWindow(state->step,FALSE);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show) {
    State state;
    WNDCLASSW wc{};
    wc.lpfnWndProc=message; wc.hInstance=instance; wc.lpszClassName=klass;
    wc.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_WINDOW+1);
    wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if(!RegisterClassW(&wc)) return 2;
    auto hwnd=CreateWindowExW(0,klass,L"APKBridge owned DEX preview",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,
                             CW_USEDEFAULT,CW_USEDEFAULT,515,255,nullptr,nullptr,instance,&state);
    if(!hwnd) return 2;
    ShowWindow(hwnd,show);
    // Fixed test folder only. The CI mode sends the real control notifications after
    // supplying owned fixture paths directly, without simulating the file dialog.
    int argc=0;
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (!argv) { DestroyWindow(hwnd); return 2; }
    if (argc==4 && std::wstring(argv[1])==L"--owned-ci") {
        auto label_is=[&](const wchar_t* expected) {
            wchar_t value[40]{};
            GetWindowTextW(state.value,value,40);
            return std::wstring(value)==expected;
        };
        wchar_t caption[100]{}, button[100]{};
        bool ok=select_owned(state,argv[2]) && label_is(L"Counter: 10");
        GetWindowTextW(hwnd,caption,100);
        GetWindowTextW(state.step,button,100);
        ok=ok && std::wstring(caption)==L"Owned trail counter" && std::wstring(button)==L"Advance by seven";
        SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(step_id,BN_CLICKED),reinterpret_cast<LPARAM>(state.step));
        ok=ok && label_is(L"Counter: 17");
        SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(step_id,BN_CLICKED),reinterpret_cast<LPARAM>(state.step));
        ok=ok && label_is(L"Counter: 24");
        SendMessageW(hwnd,WM_COMMAND,MAKEWPARAM(reset_id,BN_CLICKED),reinterpret_cast<LPARAM>(state.reset));
        ok=ok && label_is(L"Counter: 10");
        ok=ok && !select_owned(state,argv[3]) && !IsWindowEnabled(state.step);
        LocalFree(argv); DestroyWindow(hwnd);
        return ok ? 0 : 3;
    }
    LocalFree(argv);
    MSG msg{}; BOOL rc=0;
    while((rc=GetMessageW(&msg,nullptr,0,0))>0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return rc==0 ? int(msg.wParam) : 2;
}
