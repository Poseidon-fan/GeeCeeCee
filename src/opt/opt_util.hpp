#ifndef GEECEECEE_OPT_OPT_UTIL_HPP
#define GEECEECEE_OPT_OPT_UTIL_HPP

#include <memory>

#include "ir/mod.hpp"
namespace opt::util {
extern void remove_value(const std::shared_ptr<ir::Value> &value);
extern void remove_basic_block(const std::shared_ptr<ir::BasicBlock> &basic_block);
}  // namespace opt::util

#endif  // GEECEECEE_OPT_OPT_UTIL_HPP
