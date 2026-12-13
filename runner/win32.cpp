#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <stdexcept>
#include <utility>
#include "window.hpp"

namespace {
constexpr int label_id=1001, button_id=1002;
constexpr wchar_t window_class[]=L"APKBridgeP0";
struct State {
    p0::View initial;
    std::function<p0::View()> click;
    HWND label=nullptr, button=nullptr;
    bool trace=false, gui_errors=false, armed=false, painted=false;
    int exit=0;
};
std::wstring wide(const std::string& s) {
    return std::wstring(s.begin(),s.end()); // P0 DEX inputs are checked ASCII.
}

LRESULT CALLBACK dispatch(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_NCCREATE) {
        auto* create=reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (!s) return DefWindowProcW(hwnd,msg,w,l);
    try {
        if (msg==WM_CREATE) {
            const auto module=GetModuleHandleW(nullptr);
            s->label=CreateWindowExW(0,L"STATIC",wide(s->initial.label).c_str(),WS_CHILD|WS_VISIBLE|SS_LEFT,
                                     16,16,260,28,hwnd,reinterpret_cast<HMENU>(label_id),module,nullptr);
            s->button=CreateWindowExW(0,L"BUTTON",wide(s->initial.button).c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,
                                      16,54,120,32,hwnd,reinterpret_cast<HMENU>(button_id),module,nullptr);
            if (!s->label || !s->button) return -1;
            s->armed=true;
            return 0;
        }
        if (msg==WM_COMMAND && s->armed && LOWORD(w)==button_id && HIWORD(w)==BN_CLICKED &&
            reinterpret_cast<HWND>(l)==s->button) {
            if (s->trace) std::fputs("WM_COMMAND BN_CLICKED from fixture button\n",stderr);
            const auto view=s->click();
            if (!SetWindowTextW(s->label,wide(view.label).c_str()))
                throw std::runtime_error("could not update label");
            if (s->trace) std::fprintf(stderr,"DEX callback returned; label=%s\n",view.label.c_str());
            return 0;
        }
        if (msg==WM_PAINT) {
            const auto result=DefWindowProcW(hwnd,msg,w,l);
            s->painted=true;
            return result;
        }
        if (msg==WM_DESTROY) { PostQuitMessage(s->exit); return 0; }
    } catch (const std::exception& e) {
        std::fprintf(stderr,"apkbridge: %s\n",e.what());
        if (s->gui_errors) MessageBoxA(hwnd,e.what(),"APKBridge stopped the APK",MB_OK|MB_ICONWARNING);
        s->exit=1;
        if (msg==WM_CREATE) return -1;
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}

int window(p0::View initial,std::function<p0::View()> click,const wchar_t* ready_event,bool trace,bool gui_errors) {
    struct ReadyHandle { HANDLE h=nullptr; ~ReadyHandle() { if (h) CloseHandle(h); } } ready;
    if (ready_event) {
        ready.h=OpenEventW(EVENT_MODIFY_STATE,FALSE,ready_event);
        if (!ready.h) throw std::runtime_error("could not open readiness event");
    }
    const HINSTANCE module=GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.lpfnWndProc=dispatch;
    cls.hInstance=module;
    cls.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    cls.hbrBackground=reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_WINDOW+1));
    cls.lpszClassName=window_class;
    if (!RegisterClassW(&cls)) throw std::runtime_error("could not register window class");
    State state{std::move(initial),std::move(click)};
    state.trace=trace;
    state.gui_errors=gui_errors;
    HWND hwnd=CreateWindowExW(0,window_class,L"APKBridge P0",WS_OVERLAPPEDWINDOW,
                               CW_USEDEFAULT,CW_USEDEFAULT,340,190,nullptr,nullptr,module,&state);
    if (!hwnd) throw std::runtime_error("could not create fixture window");
    ShowWindow(hwnd,SW_SHOW);
    if (!RedrawWindow(hwnd,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN) || !state.painted || !state.armed)
        throw std::runtime_error("first paint or button arming failed");
    if (ready.h && !SetEvent(ready.h)) throw std::runtime_error("could not signal readiness");
    if (trace) std::fprintf(stderr,"first paint and button armed; label=%s\n",state.initial.label.c_str());
    MSG message{};
    int rc=0;
    while ((rc=GetMessageW(&message,nullptr,0,0))>0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (rc<0) throw std::runtime_error("Windows message loop failed");
    return int(message.wParam);
}

// Shared GUI code builds the same controls and follows the same paint path as the baseline.
