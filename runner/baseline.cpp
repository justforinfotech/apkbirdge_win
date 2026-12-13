#include "window.hpp"
#include <cstdio>
#include <stdexcept>
#include <string_view>

int wmain(int argc,wchar_t** argv) {
    if ((argc!=2 && argc!=4) || (argc==4 && std::wstring_view(argv[2])!=L"--ready-event")) {
        std::fputs("Usage: apkbridge-baseline <1|2> [--ready-event <name>]\n",stderr);
        return 2;
    }
    const std::wstring_view which(argv[1]);
    if (which!=L"1" && which!=L"2") return 2;
    const unsigned step=which==L"1" ? 1u : 2u;
    unsigned count=0;
    try {
        return window({"0","Add"},[&] { count+=step; return p0::View{std::to_string(count),"Add"}; },
                      argc==4 ? argv[3] : nullptr);
    } catch (const std::exception& e) {
        std::fprintf(stderr,"apkbridge-baseline: %s\n",e.what());
        return 1;
    }
}
