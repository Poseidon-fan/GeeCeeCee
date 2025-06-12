#ifndef GEECEECEE_LOG_HPP
#define GEECEECEE_LOG_HPP

#include <filesystem>
#include <iostream>
#include <sstream>
#include <windows.h>  // Windows 专用

#define ENABLE_LOG

namespace logger::color {
constexpr const char *RED = "\033[31m";
constexpr const char *GREEN = "\033[32m";
constexpr const char *YELLOW = "\033[33m";
constexpr const char *CYAN = "\033[36m";
constexpr const char *RESET = "\033[0m";
}  // namespace logger::color

namespace logger {
using namespace ::logger::color;

inline void enable_ansi_colors() {
#ifdef _WIN32
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE) {
        DWORD dwMode = 0;
        GetConsoleMode(hOut, &dwMode);
        dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        SetConsoleMode(hOut, dwMode);
    }
#endif
}

template <typename... Args>
inline void log(const char *level, const char *color, const char *file, int line, const Args &...args) {
    std::ostringstream oss;
    try {
        auto rel_path = std::filesystem::relative(std::filesystem::path(file), std::filesystem::current_path());
        oss << color << "[" << level << "] " << rel_path.string() << ":" << line << " ";
    } catch (...) {
        // downgrade to absolute path
        oss << color << "[" << level << "] " << file << ":" << line << " ";
    }
    (oss << ... << args);
    oss << RESET << std::endl;
    std::cout << oss.str();
}
#ifdef ENABLE_LOG
#define DEBUG(...) log("DEBUG", logger::CYAN, __FILE__, __LINE__, __VA_ARGS__)
#define INFO(...) log("INFO", logger::GREEN, __FILE__, __LINE__, __VA_ARGS__)
#define WARN(...) log("WARN", logger::YELLOW, __FILE__, __LINE__, __VA_ARGS__)
#define ERROR(...) log("ERROR", logger::RED, __FILE__, __LINE__, __VA_ARGS__)

#else
#define DEBUG(...)
#define INFO(...)
#define WARN(...)
#define ERROR(...)

#endif
}  // namespace logger

#endif  // GEECEECEE_LOG_HPP