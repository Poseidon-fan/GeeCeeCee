#ifndef GEECEECEE_LIVE_INFO_HPP
#define GEECEECEE_LIVE_INFO_HPP

#include <memory>
#include <unordered_set>

#include "rv_operand.hpp"

namespace backend::riscv {

class LiveInfo {
public:
    // 活跃使用集合
    std::unordered_set<std::shared_ptr<RVOperand>> live_use;

    // 活跃定义集合
    std::unordered_set<std::shared_ptr<RVOperand>> live_def;

    // 入口活跃集合
    std::unordered_set<std::shared_ptr<RVOperand>> live_in;

    // 出口活跃集合
    std::unordered_set<std::shared_ptr<RVOperand>> live_out;

    LiveInfo() = default;

    // 计算活跃信息
    void compute_liveness();
};

}  // namespace backend::riscv

#endif
