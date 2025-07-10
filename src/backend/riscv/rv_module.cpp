#include "rv_module.hpp"

namespace backend::riscv {

RVFunction::Ptr RVModule::new_function(const std::string &name) {
    auto func = RVFunction::create(name);
    functions[name] = func;
    return func;
}

std::string RVModule::emit() const {
    std::string output;

    // 生成.data段
    if (!data_variables.empty()) {
        output += ".data\n";
        output += "\t.align 2\n";
        for (const auto &gv : data_variables) {
            output += gv->printAsm();
        }
        output += "\n";
    }

    // 生成.bss段
    if (!bss_variables.empty()) {
        output += ".bss\n";
        output += "\t.align 2\n";
        for (const auto &gv : bss_variables) {
            output += gv->printAsm();
        }
        output += "\n";
    }

    // 生成浮点常量数据段
    if (!float_constants.empty()) {
        output += ".section .rodata\n";
        output += "\t.align 2\n";
        for (const auto &[val, f_const] : float_constants) {
            output += f_const->printAsm();
        }
        output += "\n";
    }

    // 生成.text段
    output += ".text\n";
    output += ".global _start\n\n";

    // 生成_start标签实现
    output += "_start:\n";
    output += "\tcall main\n";
    output += "\tli a7, 10\n";
    output += "\tecall\n\n";

    // 生成所有函数
    for (const auto &[name, func] : functions) {
        output += func->to_string();
        output += "\n";
    }

    return output;
}

RVFunction::Ptr RVModule::get_function(const std::string &name) const {
    auto it = functions.find(name);
    if (it != functions.end()) {
        return it->second;
    }
    return nullptr;
}

const std::unordered_map<std::string, RVFunction::Ptr> &RVModule::get_functions() const { return functions; }

void RVModule::add_global_variable(const RVGlobalVar::Ptr &var) {
    if (var->is_zero_initialized()) {
        bss_variables.push_back(var);
    } else {
        data_variables.push_back(var);
    }
}

RVConstFloat::Ptr RVModule::get_or_create_float_const(float val) {
    if (float_constants.find(val) == float_constants.end()) {
        auto name = ".LCF" + std::to_string(float_constants.size());
        float_constants[val] = RVConstFloat::create(val, name);
    }
    return float_constants[val];
}

void RVModule::add_bss_variable(const RVGlobalVar::Ptr &var) { bss_variables.push_back(var); }

}  // namespace backend::riscv
