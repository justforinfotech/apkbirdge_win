#pragma once
#include <filesystem>
#include <cstdint>
#include <optional>
#include <memory>
#include <string>

namespace p0 {
struct BoxStyle {
    uint32_t background=0, foreground=0;
    int left=0, top=0, right=0, bottom=0;
    int height=0, gravity=17;
    float text_size=0;
};
struct ScreenStyle {
    BoxStyle root, label, button;
};
struct View {
    std::string label, button;
    std::optional<ScreenStyle> style{};
};

class Engine {
public:
    explicit Engine(const std::filesystem::path& apk);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    View view() const;
    void click();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
