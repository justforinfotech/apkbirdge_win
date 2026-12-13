#pragma once
#include "engine.hpp"
#include <functional>
int window(p0::View initial, std::function<p0::View()> click, const wchar_t* ready_event, bool trace=false, bool gui_errors=false);

int scoreboard_window(p0::Engine& engine);
