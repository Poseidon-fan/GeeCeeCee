#ifndef GEECEECEE_RV_MODULE_HPP
#define GEECEECEE_RV_MODULE_HPP

#pragma once
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include "rv_function.hpp"
// #include "rv_global_variable.hpp"
// #include "rv_const_float.hpp"

namespace backend::riscv {

class RVModule {
public:
    using Ptr = std::shared_ptr<RVModule>;

    RVFunction::Ptr new_function(const std::string& name);
    std::string     emit() const;   // 生成完整 .S 文本

    // void add_data_var(const RVGlobalVariable::Ptr& var);
    // void add_bss_var(const RVGlobalVariable::Ptr& var);

    RVFunction::Ptr get_function(const std::string& name) const;
    const std::unordered_map<std::string, RVFunction::Ptr>& get_functions() const;

private:
    // std::vector<RVGlobalVariable::Ptr> data_global_variables;
    // std::vector<RVGlobalVariable::Ptr> bss_global_variables;
    std::unordered_map<std::string, RVFunction::Ptr> functions;
    // std::unordered_map<float, RVConstFloat::Ptr> float_constants;
};

} // namespace backend::riscv

#endif