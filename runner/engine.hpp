#pragma once
#include <filesystem>
#include <cstdint>
#include <optional>
#include <memory>
#include <string>
#include <vector>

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

struct Action { std::string label; int32_t delta; };
struct Panel {
    std::string label;
    uint32_t background, foreground;
    int font;
    int32_t score;
    std::vector<Action> actions;
};
struct Result { int32_t first, second, winner; };
struct Board {
    std::string title;
    uint32_t background;
    int padding, spacing;
    std::vector<Panel> panels;
    int rounds=0;
    std::vector<Result> history{};
};

class Engine {
public:
    explicit Engine(const std::filesystem::path& apk);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    View view() const;
    void click();
    const std::optional<Board>& board() const;
    void click(size_t panel, size_t action);
    void finish_round();
    void restart_match();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
