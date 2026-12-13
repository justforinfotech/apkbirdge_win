#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <stdexcept>
#include <utility>
#include "window.hpp"
#include "diagnostics.hpp"

namespace {
constexpr int label_id=1001, button_id=1002;
constexpr wchar_t window_class[]=L"APKBridgeP0";
struct State {
    p0::View initial;
    std::function<p0::View()> click;
    HWND label=nullptr, button=nullptr;
    bool trace=false, gui_errors=false, armed=false, painted=false;
    int exit=0;
    HFONT label_font=nullptr, button_font=nullptr;
    HBRUSH background=nullptr;
    ~State() {
        if (label_font) DeleteObject(label_font);
        if (button_font) DeleteObject(button_font);
        if (background) DeleteObject(background);
    }
};
std::wstring wide(const std::string& s) {
    return std::wstring(s.begin(),s.end()); // P0 DEX inputs are checked ASCII.
}

COLORREF rgb(uint32_t argb) {
    return RGB((argb>>16)&255,(argb>>8)&255,argb&255);
}
HFONT font(HDC dc,float sp) {
    const auto pixels=MulDiv(static_cast<int>(sp),GetDeviceCaps(dc,LOGPIXELSY),96);
    return CreateFontW(-pixels,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH | FF_SWISS,L"Segoe UI");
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
            if (s->initial.style) {
                const auto& v=*s->initial.style;
                RECT r{};
                GetClientRect(hwnd,&r);
                const auto H=GetDC(hwnd);
                if (!H) throw std::runtime_error("could not access fixture window display");
                const int dpi=GetDeviceCaps(H,LOGPIXELSY);
                const auto px=[&](int n) { return MulDiv(n,dpi,96); };
                s->label_font=font(H,v.label.text_size);
                s->button_font=font(H,v.button.text_size);
                ReleaseDC(hwnd,H);
                s->background=CreateSolidBrush(rgb(v.root.background));
                if (!s->label_font || !s->button_font || !s->background) throw std::runtime_error("could not initialize style");
                const int width=r.right-px(v.root.left+v.root.right);
                if (width<60) throw std::runtime_error("fixture window too narrow");
                s->label=CreateWindowExW(0,L"STATIC",wide(s->initial.label).c_str(),WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,
                    px(v.root.left),px(v.root.top),width,px(v.label.height),hwnd,reinterpret_cast<HMENU>(label_id),module,nullptr);
                s->button=CreateWindowExW(0,L"BUTTON",wide(s->initial.button).c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
                    px(v.root.left),px(v.root.top+v.label.height),width,px(v.button.height),hwnd,reinterpret_cast<HMENU>(button_id),module,nullptr);
            } else {
                s->label=CreateWindowExW(0,L"STATIC",wide(s->initial.label).c_str(),WS_CHILD|WS_VISIBLE|SS_LEFT,
                    16,16,260,28,hwnd,reinterpret_cast<HMENU>(label_id),module,nullptr);
                s->button=CreateWindowExW(0,L"BUTTON",wide(s->initial.button).c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,
                    16,54,120,32,hwnd,reinterpret_cast<HMENU>(button_id),module,nullptr);
            }
            if (!s->label || !s->button) return -1;
            s->armed=true;
            return 0;
        }
        if (msg==WM_ERASEBKGND && s->background) {
            RECT r{}; GetClientRect(hwnd,&r);
            FillRect(reinterpret_cast<HDC>(w),&r,s->background);
            return 1;
        }
        if (msg==WM_DRAWITEM && s->initial.style && (w==label_id || w==button_id)) {
            const auto* draw=reinterpret_cast<DRAWITEMSTRUCT*>(l);
            const auto& v=*s->initial.style;
            const bool label=w==label_id;
            const auto& c=label ? v.label : v.button;
            RECT r=draw->rcItem;
            if (label) FillRect(draw->hDC,&r,s->background);
            else {
                HBRUSH fill=CreateSolidBrush(rgb(c.background));
                if (fill) { FillRect(draw->hDC,&r,fill); DeleteObject(fill); }
            }
            auto old=SelectObject(draw->hDC,label?s->label_font:s->button_font);
            SetBkMode(draw->hDC,TRANSPARENT);
            SetTextColor(draw->hDC,rgb(c.foreground));
            wchar_t text[128]{};
            GetWindowTextW(draw->hwndItem,text,128);
            DrawTextW(draw->hDC,text,-1,&r,DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|(c.gravity==3 ? DT_LEFT : DT_CENTER));
            if (!label && (draw->itemState & (ODS_SELECTED | ODS_FOCUS))) {
                InflateRect(&r,-4,-4);
                DrawFocusRect(draw->hDC,&r);
            }
            SelectObject(draw->hDC,old);
            return TRUE;
        }
        if (msg==WM_COMMAND && s->armed && LOWORD(w)==button_id && HIWORD(w)==BN_CLICKED &&
            reinterpret_cast<HWND>(l)==s->button) {
            if (s->trace) std::fputs("WM_COMMAND BN_CLICKED from fixture button\n",stderr);
            const auto view=s->click();
            if (!SetWindowTextW(s->label,wide(view.label).c_str()))
                throw std::runtime_error("could not update label");
            InvalidateRect(s->label,nullptr,TRUE);
            if (s->trace) std::fprintf(stderr,"DEX callback returned; label=%s\n",view.label.c_str());
            return 0;
        }
        if (msg==WM_PAINT) {
            const auto result=DefWindowProcW(hwnd,msg,w,l);
            s->painted=true;
            return result;
        }
        if (msg==WM_DESTROY) { diagnostic::write(diagnostic::File::debug,"fixture window closed"); PostQuitMessage(s->exit); return 0; }
    } catch (const std::exception& e) {
        if (std::string_view(e.what()).starts_with("unsupported "))
            diagnostic::write(diagnostic::File::debug,"fixture stopped: unsupported opcode or API");
        else diagnostic::failure("fixture stopped after window or callback error");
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
    DWORD frame=WS_OVERLAPPEDWINDOW;
    int width=340,height=190;
    if (state.initial.style) {
        frame=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
        const auto& v=*state.initial.style;
        const auto H=GetDC(nullptr);
        const int dpi=H ? GetDeviceCaps(H,LOGPIXELSY) : 96;
        if (H) ReleaseDC(nullptr,H);
        RECT r{0,0,MulDiv(360,dpi,96),MulDiv(v.root.top+v.label.height+v.button.height+v.root.bottom,dpi,96)};
        AdjustWindowRectEx(&r,frame,FALSE,0);
        width=r.right-r.left; height=r.bottom-r.top;
    }
    HWND hwnd=CreateWindowExW(0,window_class,state.initial.style ? L"APKBridge styled counter" : L"APKBridge P0",frame,
                               CW_USEDEFAULT,CW_USEDEFAULT,width,height,nullptr,nullptr,module,&state);
    if (!hwnd) throw std::runtime_error("could not create fixture window");
    ShowWindow(hwnd,SW_SHOW);
    diagnostic::write(diagnostic::File::debug,"fixture window shown");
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
