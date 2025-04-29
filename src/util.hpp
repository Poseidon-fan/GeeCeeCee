#ifndef GEECEECEE_UTIL_HPP
#define GEECEECEE_UTIL_HPP

#include <iostream>
#include <string>

// define an enum class, automatically overload the << operator by given format
#define PRETTY_PRINT_ENUM_CLASS(name, format, ...)                  \
    enum class name { __VA_ARGS__ };                                \
    inline std::ostream &operator<<(std::ostream &os, name value) { \
        static const char *names[] = {#__VA_ARGS__};                \
        std::cout << #__VA_ARGS__;                                  \
        auto index = static_cast<std::size_t>(value);               \
        if (index < sizeof(names) / sizeof(names[0])) {             \
            std::string fmt = format;                               \
            auto pos = fmt.find("%s");                              \
            if (pos != std::string::npos) {                         \
                fmt.replace(pos, 2, names[index]);                  \
            }                                                       \
            os << fmt;                                              \
        } else {                                                    \
            os << "UNKNOWN";                                        \
        }                                                           \
        return os;                                                  \
    }

// // 使用宏定义枚举类，并指定输出格式
// DEFINE_ENUM_WITH_STRING_CONVERSIONS(Color, "[%s]", RED, GREEN, BLUE)

// int main() {
//     Color myColor = Color::GREEN;
//     std::cout << "My color is: " << myColor << std::endl;
//     return 0;
// }

#endif  // GEECEECEE_UTIL_HPP