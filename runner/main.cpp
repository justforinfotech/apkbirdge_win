#include "engine.hpp"
#include "inspection.hpp"
#include <cstdio>
#include <iostream>
#include <string_view>

#ifdef _WIN32
#include "window.hpp"
#include "diagnostics.hpp"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
int wmain(int argc,wchar_t** argv) {
    using View=std::wstring_view;
    constexpr View match=L"--match", board=L"--board", style=L"--style", headless=L"--headless", ready=L"--ready-event", trace=L"--trace-clicks", gui=L"--gui-child";
    const bool child=argc==3 && View(argv[2])==gui;
    if (child) {
        diagnostic::enable();
        diagnostic::write(diagnostic::File::debug,"runner started for launcher");
    }
#else
int main(int argc,char** argv) {
    using View=std::string_view;
    constexpr View match="--match", board="--board", style="--style", headless="--headless";
#endif
    try {
#ifdef _WIN32
        if (argc==3 && View(argv[1])==L"--inspect") {
#else
        if (argc==3 && View(argv[1])=="--inspect") {
#endif
            const auto info=p0::inspect(argv[2]);
            std::cout<<p0::inspection_code(info.code)<<'\n'<<info.bytes<<'\n'<<info.sha256<<'\n';
            return 0;
        }
        if (argc==3 && View(argv[1])==match) {
            p0::Engine engine(argv[2]);
            const auto& data=engine.board();
            if (!data || !data->rounds) throw std::runtime_error("expected match resource");
            const auto show=[&] {
                std::cout<<data->history.size()<<'/'<<data->rounds<<' '<<data->panels[0].score<<' '<<data->panels[1].score;
                for (const auto& r:data->history) std::cout<<" | "<<r.first<<':'<<r.second<<':'<<r.winner;
                std::cout<<'\n';
            };
            show();
            engine.click(0,0); show();
            engine.click(0,1); show();
            engine.click(1,0); show();
            engine.finish_round(); show();
            engine.click(0,1); engine.finish_round(); show();
            if (data->rounds>2) { engine.finish_round(); show(); }
            engine.click(1,0); show();
            engine.finish_round(); show();
            engine.restart_match(); show();
            return 0;
        }
        if (argc==3 && View(argv[1])==board) {
            p0::Engine engine(argv[2]);
            const auto& v=engine.board();
            if (!v) throw std::runtime_error("expected scoreboard resource");
            std::cout<<v->title<<'|'<<std::hex<<v->background<<std::dec<<'|'<<v->padding<<'|'<<v->spacing<<'\n';
            for (const auto& p:v->panels) {
                std::cout<<p.label<<'|'<<std::hex<<p.background<<'|'<<p.foreground<<std::dec<<'|'<<p.font;
                for (const auto& a:p.actions) std::cout<<'|'<<a.label<<':'<<a.delta;
                std::cout<<'\n';
            }
            const auto scores=[&] { for (const auto& p:v->panels) std::cout<<p.score<<' '; std::cout<<'\n'; };
            scores();
            for (size_t i=0;i<v->panels.size();++i)
                for (size_t j=0;j<v->panels[i].actions.size();++j) { engine.click(i,j); scores(); }
            return 0;
        }
        if (argc==3 && View(argv[1])==style) {
            p0::Engine engine(argv[2]);
            auto appearance=engine.view().style;
            if (!appearance) { std::cout<<"default\n"; return 0; }
            const auto& v=*appearance;
            std::cout<<std::hex<<v.root.background<<' '<<v.label.foreground<<' '
                     <<v.button.background<<' '<<v.button.foreground<<std::dec<<' '
                     <<v.root.left<<' '<<v.root.top<<' '<<v.root.right<<' '<<v.root.bottom<<' '
                     <<v.label.text_size<<' '<<v.label.height<<' '<<v.label.gravity<<' '
                     <<v.button.text_size<<' '<<v.button.height<<'\n';
            return 0;
        }
        if (argc==3 && View(argv[1])==headless) {
            p0::Engine engine(argv[2]);
            std::cout<<engine.view().label<<'\n';
            for (int i=0;i<2;++i) {
                engine.click();
                std::cout<<engine.view().label<<'\n';
            }
            return 0;
        }
#ifdef _WIN32
        if (child || argc==2 || (argc==3 && View(argv[2])==trace) || (argc==4 && View(argv[2])==ready)) {
            p0::Engine engine(argv[1]);
            if (child) diagnostic::write(diagnostic::File::debug,"fixture loaded and execution admitted");
            if (engine.board()) return scoreboard_window(engine);
            return window(engine.view(),[&] { engine.click(); return engine.view(); },
                          argc==4 ? argv[3] : nullptr, argc==3 && !child, child);
        }
        std::cerr<<"Usage: apkbridge <apk> [--trace-clicks | --ready-event <name>] or apkbridge --headless <apk>\n";
#else
        std::cerr<<"Usage: apkbridge --headless <apk>\n";
#endif
        return 2;
    } catch (const std::exception& e) {
        #ifdef _WIN32
        if (child) {
            const std::string_view what=e.what();
            if (what.starts_with("unapproved APK")) diagnostic::write(diagnostic::File::debug,"execution blocked: fixture not admitted");
            else if (what.starts_with("unsupported ")) diagnostic::write(diagnostic::File::debug,"execution blocked: unsupported feature");
            else if (what=="cannot open fixture APK" || what=="cannot read fixture APK") diagnostic::write(diagnostic::File::debug,"runner could not read fixture");
            else diagnostic::failure("runner terminated after unexpected startup or load error");
            MessageBoxA(nullptr,e.what(),"APKBridge could not open the APK",MB_OK|MB_ICONWARNING);
        }
#endif
        std::cerr<<"apkbridge: "<<e.what()<<'\n';
        return 1;
    }
}
