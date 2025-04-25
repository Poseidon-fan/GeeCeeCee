#ifndef GEE_CEE_CEE_LOG_HPP
#define GEE_CEE_CEE_LOG_HPP

#include <iostream>
#include <sstream>

#define LOG_RED "\033[31m"
#define LOG_GREEN "\033[32m"
#define LOG_YELLOW "\033[33m"
#define LOG_CYAN "\033[36m"
#define LOG_RESET "\033[0m"

#define ENABLE_LOG

template <typename... Args>
inline void log(const char *level, const char *color, const char *file, int line, const Args &...args) {
    std::ostringstream oss;
    oss << color << "[" << level << "] " << file << ":" << line << " ";
    (oss << ... << args);
    oss << LOG_RESET << std::endl;
    std::cout << oss.str();
}

#ifdef ENABLE_LOG
#define DEBUG(...) log("DEBUG", LOG_CYAN, __FILE__, __LINE__, __VA_ARGS__)
#define INFO(...) log("INFO", LOG_GREEN, __FILE__, __LINE__, __VA_ARGS__)
#define WARN(...) log("WARN", LOG_YELLOW, __FILE__, __LINE__, __VA_ARGS__)
#define ERROR(...) log("ERROR", LOG_RED, __FILE__, __LINE__, __VA_ARGS__)

#else
#define DEBUG(...)
#define INFO(...)
#define WARN(...)
#define ERROR(...)

#endif

#endif  // GEE_CEE_CEE_LOG_HPP