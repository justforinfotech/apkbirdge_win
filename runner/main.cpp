#include "engine.hpp"
#include <cstdio>
#include <iostream>
#include <string_view>

#ifdef _WIN32
#include "window.hpp"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
int wmain(int argc,wchar_t** argv) {
    using View=std::wstring_view;
    constexpr View style=L"--style", headless=L"--headless", ready=L"--ready-event", trace=L"--trace-clicks", gui=L"--gui-child";
    const bool child=argc==3 && View(argv[2])==gui;
#else
int main(int argc,char** argv) {
    using View=std::string_view;
    constexpr View style="--style", headless="--headless";
#endif
    try {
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
        if (child) MessageBoxA(nullptr,e.what(),"APKBridge could not open the APK",MB_OK|MB_ICONWARNING);
#endif
        std::cerr<<"apkbridge: "<<e.what()<<'\n';
        return 1;
    }
}
