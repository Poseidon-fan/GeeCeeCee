#ifndef GEECEECEE_RV_GLOBAL_VAR_HPP
#define GEECEECEE_RV_GLOBAL_VAR_HPP

#pragma once
#include <memory>
#include <string>

#include "../../ir/value.hpp"

namespace backend::riscv {

class RVGlobalVar {
public:
    using Ptr = std::shared_ptr<RVGlobalVar>;

    static Ptr create(ir::GlobalVariable *gv);

    std::string printAsm() const;
    bool is_zero_initialized() const;

private:
    explicit RVGlobalVar(ir::GlobalVariable *gv);

    ir::GlobalVariable *gv;
};

}  // namespace backend::riscv

#endif  // GEECEECEE_RV_GLOBAL_VAR_HPP
