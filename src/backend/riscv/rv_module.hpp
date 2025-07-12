#ifndef GEECEECEE_RV_MODULE_HPP
#define GEECEECEE_RV_MODULE_HPP

#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "rv_const_float.hpp"
#include "rv_function.hpp"
#include "rv_global_var.hpp"

namespace backend::riscv {

class RVModule {
public:
    using Ptr = std::shared_ptr<RVModule>;

    RVFunction::Ptr new_function(const std::string &name);
    std::string emit() const;  // 生成完整 .S 文本

    void add_global_variable(const RVGlobalVar::Ptr &var);
    void add_bss_variable(const RVGlobalVar::Ptr &var);
    RVConstFloat::Ptr get_or_create_float_const(float val) {
        if (float_constants.find(val) == float_constants.end()) {
            auto name = "float" + std::to_string(float_constants.size());
            float_constants[val] = RVConstFloat::create(val, name);
        }
        return float_constants[val];
    }

    RVFunction::Ptr get_function(const std::string &name) const;
    const std::unordered_map<std::string, RVFunction::Ptr> &get_functions() const;

private:
    std::vector<RVGlobalVar::Ptr> data_variables;
    std::vector<RVGlobalVar::Ptr> bss_variables;
    std::unordered_map<std::string, RVFunction::Ptr> functions;
    std::unordered_map<float, RVConstFloat::Ptr> float_constants;
};

}  // namespace backend::riscv

#endif
