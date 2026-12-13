#pragma once
#ifdef _WIN32
namespace diagnostic {
enum class File { debug, crash };
// Callers pass fixed messages only. Never pass user input, paths or exception text.
bool write(File file,const char* event) noexcept;
void enable() noexcept;
bool active() noexcept;
void failure(const char* where) noexcept;
}
#endif
