#include "rv_module.hpp"

#include <cstring>

namespace backend::riscv {

RVModule::RVModule() = default;

RVModule::~RVModule() {
    for (auto& kv : float_constants) {
        delete kv.second;
    }
    float_constants.clear();
    for (auto& kv : functions) {
        delete kv.second;
    }
    functions.clear();
    for (auto* var : data_variables) {
        delete var;
    }
    data_variables.clear();
    for (auto* var : bss_variables) {
        delete var;
    }
    bss_variables.clear();
}

RVFunction* RVModule::new_function(const std::string &name) {
    auto func = RVFunction::create(name);
    functions[name] = func;
    return func;
}

std::string RVModule::emit() const {
    std::string output;

    // 生成浮点常量数据段（放在最前面，保证label先定义）
    if (!float_constants.empty()) {
        output += ".section .srodata.cst4,\"aM\",@progbits,4\n";
        output += "    .align 2\n";
        int idx = 0;
        for (const auto &[val, f_const] : float_constants) {
            output += "float" + std::to_string(idx++) + ":\n";
            int i_val;
            std::memcpy(&i_val, &val, sizeof(int));
            output += "    .word " + std::to_string(i_val) + "\n";
        }
        output += "\n";
    }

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

    // 生成.text段
    output += ".text\n";
    
    // 先输出main函数
    for (const auto &[name, func] : functions) {
        if (name == "main") {
            output += func->to_string();
            output += "\n";
            break;
        }
    }
    
    // 再输出其他函数
    for (const auto &[name, func] : functions) {
        if (name != "main") {
            output += func->to_string();
            output += "\n";
        }
    }

    return output;
}

RVFunction* RVModule::get_function(const std::string &name) const {
    auto it = functions.find(name);
    if (it != functions.end()) {
        return it->second;
    }
    return nullptr;
}

const std::unordered_map<std::string, RVFunction*>& RVModule::get_functions() const { return functions; }

void RVModule::add_global_variable(RVGlobalVar* var) {
    if (var->is_zero_initialized()) {
        bss_variables.push_back(var);
    } else {
        data_variables.push_back(var);
    }
}

void RVModule::add_bss_variable(RVGlobalVar* var) { bss_variables.push_back(var); }

}  // namespace backend::riscv
