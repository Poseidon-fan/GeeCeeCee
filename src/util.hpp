#ifndef GEECEECEE_UTIL_HPP
#define GEECEECEE_UTIL_HPP

template <typename... Args>
struct overloaded : Args... {  // NOLINT
    using Args::operator()...;
};

template <typename... Args>
overloaded(Args...) -> overloaded<Args...>;

#endif
