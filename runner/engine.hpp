#pragma once
#include <filesystem>
#include <memory>
#include <string>

namespace p0 {
struct View {
    std::string label, button;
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
