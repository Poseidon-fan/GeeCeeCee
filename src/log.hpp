#ifndef GEECEECEE_LOG_HPP
#define GEECEECEE_LOG_HPP

#include <filesystem>
#include <iostream>
#include <sstream>
#include <string_view>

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
namespace fs = std::filesystem;

enum class LogLevel { DEBUG, INFO, WARN, ERROR };

// make cur_log_level inside a function to avoid static var init related problem
inline LogLevel &get_cur_log_level() {
    static LogLevel cur_log_level = LogLevel::ERROR;
    return cur_log_level;
}

inline void set_log_level(LogLevel level) { get_cur_log_level() = level; }

inline LogLevel get_log_level() { return get_cur_log_level(); }

template <typename... Args>
inline void log(
    LogLevel level, const char *level_str, const char *color, const char *file, int line, const Args &...args) {
    if (level < get_cur_log_level()) {
        return;
    }
    std::ostringstream oss;
    try {
        auto rel_path = fs::relative(fs::path(file), fs::current_path());
        oss << color << "[" << level_str << "] " << rel_path.string() << ":" << line << " ";
    } catch (...) {
        // downgrade to absolute path
        oss << color << "[" << level_str << "] " << file << ":" << line << " ";
    }
    (oss << ... << args);
    oss << RESET << std::endl;
    std::cout << oss.str();
}
#ifdef ENABLE_LOG
#define DEBUG(...) log(logger::LogLevel::DEBUG, "DEBUG", logger::CYAN, __FILE__, __LINE__, __VA_ARGS__)
#define INFO(...) log(logger::LogLevel::INFO, "INFO ", logger::GREEN, __FILE__, __LINE__, __VA_ARGS__)
#define WARN(...) log(logger::LogLevel::WARN, "WARN ", logger::YELLOW, __FILE__, __LINE__, __VA_ARGS__)
#define ERROR(...) log(logger::LogLevel::ERROR, "ERROR", logger::RED, __FILE__, __LINE__, __VA_ARGS__)

#else
#define DEBUG(...)
#define INFO(...)
#define WARN(...)
#define ERROR(...)

#endif

inline const auto LAUNCH_TIME = std::chrono::system_clock::now();
const fs::path LOG_PATH = fs::current_path() / "log" / []() {
    auto time_t_val = std::chrono::system_clock::to_time_t(LAUNCH_TIME);

    std::stringstream ss;
    ss << std::put_time(std::localtime(&time_t_val), "%Y-%m-%d %H:%M:%S");
    return ss.str();
}();

inline std::string log_to_file(std::string_view file_name, std::string_view content) {
    auto log_file_path = LOG_PATH / file_name;
    // Create parent directories if they don't exist
    std::filesystem::create_directories(log_file_path.parent_path());

    // Open and write to file using FILE API
    FILE *fp = fopen(log_file_path.string().c_str(), "a");
    if (!fp) {
        throw std::runtime_error("Failed to open log file: " + log_file_path.string());
    }

    // Write content to file
    size_t written = fwrite(content.data(), 1, content.size(), fp);
    if (written != content.size()) {
        fclose(fp);
        throw std::runtime_error("Failed to write to log file: " + log_file_path.string());
    }

    fclose(fp);
    try {
        return std::filesystem::relative(log_file_path, std::filesystem::current_path()).string();
    } catch (...) {
        return log_file_path.string();
    }
}

}  // namespace logger

#endif  // GEECEECEE_LOG_HPP