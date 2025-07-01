#ifndef GEECEECEE_RV_FUNCTION_HPP
#define GEECEECEE_RV_FUNCTION_HPP

#pragma once
#include <memory>
#include <string>
#include <vector>
#include "rv_basic_block.hpp"

namespace backend::riscv {

class RVFunction : public std::enable_shared_from_this<RVFunction> {
public:
    using Ptr = std::shared_ptr<RVFunction>;
    static Ptr create(std::string name);

    RVBasicBlock::Ptr new_block(std::string label = "");
    const auto&       get_blocks() const { return blocks; }

    std::string to_string() const; // .globl name\nname:\n  ...

private:
    explicit RVFunction(std::string n) : func_name(std::move(n)) {}
    std::string                      func_name;
    std::vector<RVBasicBlock::Ptr>   blocks;
    // 可附加栈帧大小、寄存器保存集等信息
};

} // namespace backend::riscv


#endif
