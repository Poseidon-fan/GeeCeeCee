#ifndef GEECEECEE_RV_GLOBAL_VAR_HPP
#define GEECEECEE_RV_GLOBAL_VAR_HPP

#pragma once
#include <memory>
#include <string>

#include "../../ir/value.hpp"

namespace backend::riscv {

class RVGlobalVar {
public:
    std::string printAsm() const;
    bool is_zero_initialized() const;

    // 构造函数和析构函数公开
    explicit RVGlobalVar(ir::GlobalVariable *gv, bool is_zero_init);
    ~RVGlobalVar();

private:
    ir::GlobalVariable *gv;
    bool is_zero_init_ = false;
};

}  // namespace backend::riscv

#endif  // GEECEECEE_RV_GLOBAL_VAR_HPP
