#pragma once
#include <filesystem>
#include <string>

namespace p0 {
struct Inspection {
    enum Code { approved, other_zip, not_zip, too_large, unreadable };
    Code code;
    size_t bytes=0;
    std::string sha256;
};
Inspection inspect(const std::filesystem::path& path);
const char* inspection_code(Inspection::Code code);
}
