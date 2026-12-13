#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>
#include "window.hpp"
#include "diagnostics.hpp"

namespace {
constexpr wchar_t class_name[]=L"APKBridgeBoard";
constexpr int first_id=1200, finish_id=1300, restart_id=1301;
std::wstring wide(const std::string& s) { return {s.begin(),s.end()}; }
COLORREF rgb(uint32_t n) { return RGB((n>>16)&255,(n>>8)&255,n&255); }
struct Fonts {
    HFONT title=nullptr, team=nullptr;
    std::vector<HFONT> score;
    ~Fonts() {
        if (title) DeleteObject(title);
        if (team) DeleteObject(team);
        for (auto item:score) if (item) DeleteObject(item);
    }
};
struct Control { HWND hwnd; size_t panel, action; };
struct State {
    p0::Engine& engine;
    int dpi, status=0;
    Fonts fonts;
    std::vector<Control> controls;
    HWND finish=nullptr, restart=nullptr;
    int px(int value) const { return MulDiv(value,dpi,96); }
};
void refresh(State& s,HWND hwnd) {
    const auto& b=*s.engine.board();
    const bool open=b.history.size()<size_t(b.rounds);
    if (s.finish) EnableWindow(s.finish,open);
    for (const auto& control:s.controls) EnableWindow(control.hwnd,open);
    InvalidateRect(hwnd,nullptr,FALSE);
}
void fill(HDC dc,const RECT& rect,COLORREF c) {
    HBRUSH brush=CreateSolidBrush(c);
    if (brush) { FillRect(dc,&rect,brush); DeleteObject(brush); }
}
HFONT font(int pixels,int weight) {
    return CreateFontW(-pixels,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
}
void text(HDC dc,RECT rect,HFONT f,COLORREF ink,const std::string& value) {
    auto previous=SelectObject(dc,f);
    SetTextColor(dc,ink); SetBkMode(dc,TRANSPARENT);
    auto w=wide(value);
    DrawTextW(dc,w.c_str(),-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    SelectObject(dc,previous);
}
RECT panel_rect(const p0::Board& b,const State& s,int width,size_t index) {
    const int padding=s.px(b.padding), spacing=s.px(b.spacing), n=int(b.panels.size());
    const int available=width-2*padding-(n-1)*spacing;
    int lo=padding+int(index)*spacing+available*int(index)/n;
    int hi=padding+int(index)*spacing+available*(int(index)+1)/n;
    return {lo,padding+s.px(52),hi,padding+s.px(240)};
}
LRESULT CALLBACK board_handler(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_NCCREATE) {
        const auto* c=reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(c->lpCreateParams));
    }
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (!s) return DefWindowProcW(hwnd,msg,w,l);
    const auto& board=*s->engine.board();
    try {
        if (msg==WM_CREATE) {
            RECT client{}; GetClientRect(hwnd,&client);
            s->fonts.title=font(s->px(23),FW_SEMIBOLD);
            s->fonts.team=font(s->px(16),FW_SEMIBOLD);
            for (size_t i=0;i<board.panels.size();++i) {
                const auto& panel=board.panels[i];
                s->fonts.score.push_back(font(s->px(panel.font),FW_BOLD));
                auto rect=panel_rect(board,*s,client.right,i);
                const int space=s->px(8), inner=s->px(12), n=int(panel.actions.size());
                const int available=rect.right-rect.left-2*inner-(n-1)*space;
                for (size_t j=0;j<panel.actions.size();++j) {
                    int x=rect.left+inner+int(j)*space+available*int(j)/n;
                    int width=available*(int(j)+1)/n-available*int(j)/n;
                    int id=first_id+int(s->controls.size());
                    auto btn=CreateWindowExW(0,L"BUTTON",wide(panel.actions[j].label).c_str(),
                        WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,x,rect.bottom-s->px(54),width,s->px(38),
                        hwnd,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
                    if (!btn) throw std::runtime_error("could not create scoreboard control");
                    SendMessageW(btn,WM_SETFONT,reinterpret_cast<WPARAM>(s->fonts.team),TRUE);
                    s->controls.push_back({btn,i,j});
                }
            }
            if (board.rounds) {
                const auto button=[&](const wchar_t* label,int id,int left) {
                    auto control=CreateWindowExW(0,L"BUTTON",label,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,
                        s->px(board.padding+left),s->px(board.padding+249),s->px(124),s->px(35),hwnd,
                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
                    if (!control) throw std::runtime_error("could not create match control");
                    SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(s->fonts.team),TRUE);
                    return control;
                };
                s->finish=button(L"Finish round",finish_id,0);
                s->restart=button(L"New match",restart_id,136);
            }
            return 0;
        }
        if (msg==WM_COMMAND && HIWORD(w)==BN_CLICKED) {
            if (LOWORD(w)==finish_id && reinterpret_cast<HWND>(l)==s->finish && s->finish) {
                s->engine.finish_round(); refresh(*s,hwnd); return 0;
            }
            if (LOWORD(w)==restart_id && reinterpret_cast<HWND>(l)==s->restart && s->restart) {
                s->engine.restart_match(); refresh(*s,hwnd); return 0;
            }
            const int index=LOWORD(w)-first_id;
            if (index>=0 && size_t(index)<s->controls.size() && s->controls[size_t(index)].hwnd==reinterpret_cast<HWND>(l)) {
                const auto& c=s->controls[size_t(index)];
                s->engine.click(c.panel,c.action);
                RECT client{}; GetClientRect(hwnd,&client);
                RECT changed=panel_rect(board,*s,client.right,c.panel);
                changed.bottom=changed.top+s->px(127);
                InvalidateRect(hwnd,&changed,FALSE);
                return 0;
            }
        }
        if (msg==WM_PAINT) {
            PAINTSTRUCT draw{};
            HDC dc=BeginPaint(hwnd,&draw);
            RECT client{}; GetClientRect(hwnd,&client);
            fill(dc,client,rgb(board.background));
            const int inset=s->px(board.padding);
            const auto c=board.background;
            const uint32_t light=(((c>>16)&255)*299+((c>>8)&255)*587+(c&255)*114)/1000;
            text(dc,{inset,inset,client.right-inset,inset+s->px(40)},s->fonts.title,
                 light>138 ? RGB(24,38,43) : RGB(232,242,252),board.title);
            for (size_t i=0;i<board.panels.size();++i) {
                const auto& p=board.panels[i];
                auto rect=panel_rect(board,*s,client.right,i);
                fill(dc,rect,rgb(p.background));
                text(dc,{rect.left,rect.top+s->px(8),rect.right,rect.top+s->px(46)},s->fonts.team,rgb(p.foreground),p.label);
                text(dc,{rect.left,rect.top+s->px(48),rect.right,rect.top+s->px(119)},s->fonts.score.at(i),
                     rgb(p.foreground),std::to_string(p.score));
            }
            if (board.rounds) {
                const auto ink=light>138 ? RGB(24,38,43) : RGB(232,242,252);
                const bool complete=board.history.size()==size_t(board.rounds);
                const auto status=complete ? std::string("Match complete") :
                    "Round " + std::to_string(board.history.size()+1) + " / " + std::to_string(board.rounds);
                const auto row=[&](int y,const std::string& line) {
                    const auto off=s->px(board.padding+y);
                    text(dc,{inset,off,client.right-inset,off+s->px(24)},s->fonts.team,ink,line);
                };
                row(290,status);
                if (board.history.empty()) row(318,"No completed rounds");
                for (size_t i=0;i<board.history.size();++i) {
                    const auto& result=board.history[i];
                    const auto winner=result.winner ? board.panels.at(size_t(result.winner-1)).label : std::string("Draw");
                    row(318+int(i)*26,"Round "+std::to_string(i+1)+": "+std::to_string(result.first)+" - "+
                        std::to_string(result.second)+"  |  "+winner);
                }
            }
            EndPaint(hwnd,&draw);
            return 0;
        }
        if (msg==WM_DESTROY) { diagnostic::write(diagnostic::File::debug,"fixture window closed"); PostQuitMessage(s->status); return 0; }
    } catch(const std::exception& error) {
        diagnostic::failure("scoreboard stopped after window or callback error");
        MessageBoxA(hwnd,error.what(),"APKBridge scoreboard",MB_OK|MB_ICONWARNING);
        s->status=1;
        if (msg==WM_CREATE) return -1;
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}

int scoreboard_window(p0::Engine& engine) {
    const auto h=GetDC(nullptr);
    int dpi=h ? GetDeviceCaps(h,LOGPIXELSY) : 96;
    if (h) ReleaseDC(nullptr,h);
    State state{engine,dpi,0,{}, {},nullptr,nullptr};
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc=board_handler; wc.hInstance=instance; wc.lpszClassName=class_name;
    wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if (!RegisterClassW(&wc)) throw std::runtime_error("could not register scoreboard window");
    constexpr DWORD frame=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
    const auto& b=*engine.board();
    RECT size{0,0,state.px(225*int(b.panels.size())+2*b.padding+(int(b.panels.size())-1)*b.spacing),
                  state.px((b.rounds ? 322+26*b.rounds : 240)+2*b.padding)};
    AdjustWindowRectEx(&size,frame,FALSE,0);
    HWND hwnd=CreateWindowExW(0,class_name,wide(b.title).c_str(),frame,CW_USEDEFAULT,CW_USEDEFAULT,
        size.right-size.left,size.bottom-size.top,nullptr,nullptr,instance,&state);
    if (!hwnd) throw std::runtime_error("could not create scoreboard window");
    ShowWindow(hwnd,SW_SHOW);
    diagnostic::write(diagnostic::File::debug,"fixture window shown");
    MSG msg{};
    BOOL rc;
    while ((rc=GetMessageW(&msg,nullptr,0,0))>0) {
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    return rc==0 ? int(msg.wParam) : 1;
}
