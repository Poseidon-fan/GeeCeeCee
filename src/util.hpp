#ifndef GEECEECEE_UTIL_HPP
#define GEECEECEE_UTIL_HPP

#include <charconv>
#include <string_view>
template <typename... Args>
struct overloaded : Args... {  // NOLINT
    using Args::operator()...;
};

template <typename... Args>
overloaded(Args...) -> overloaded<Args...>;

inline bool can_parse_to_int(std::string_view str) {
    int value;
    auto [ptr, ec] = std::from_chars(str.data(), str.data() + str.size(), value);

    // 检查是否成功解析并且解析到字符串末尾（确保整个字符串都有效）
    return ec == std::errc() && ptr == str.data() + str.size();
}

#endif
