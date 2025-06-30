#ifndef GEECEECEE_OPT_OPT_UTIL_HPP
#define GEECEECEE_OPT_OPT_UTIL_HPP

#include <memory>

#include "ir/mod.hpp"
namespace opt::util {
extern void remove_value(const std::shared_ptr<ir::Value> &value);
}  // namespace opt::util

#endif  // GEECEECEE_OPT_OPT_UTIL_HPP
