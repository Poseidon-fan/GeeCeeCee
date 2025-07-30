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

    // 添加汇编代码开头的指令
    output += ".option nopic\n";
    // output += ".attribute arch, \"rv64i2p1_m2p0_a2p1_f2p2_d2p2_c2p0_zicsr2p0_zifencei2p0_zba1p0_zbb1p0\"\n";
    output += ".attribute unaligned_access, 0\n";
    output += ".attribute stack_align, 16\n";
    output += ".global main\n\n";

    // 生成函数类型声明
    for (const auto &[name, func] : functions) {
        if (!func->get_blocks().empty()) {
            // 去掉函数名前面的@符号
            std::string func_name = name;
            if (func_name[0] == '@') {
                func_name = func_name.substr(1);
            }
            output += ".type " + func_name + ", @function\n";
        }
    }
    output += "\n";

    // 生成.bss段
    if (!bss_variables.empty()) {
        output += ".bss\n";
        for (const auto &gv : bss_variables) {
            output += ".align 3\n";
            output += gv->to_string();
        }
        output += "\n";
    }

    // 生成.data段
    if (!data_variables.empty()) {
        output += ".data\n";
        for (const auto &gv : data_variables) {
            output += ".align 2\n";
            output += gv->to_string();
        }
        output += "\n";
    }

    // 生成浮点常量数据段
    if (!float_constants.empty()) {
        output += ".section .srodata.cst4,\"aM\",@progbits,4\n";
        output += "    .align 2\n";
        for (const auto &[val, f_const] : float_constants) {
            output += f_const->getName() + ":\n";
            int i_val;
            std::memcpy(&i_val, &val, sizeof(int));
            output += "    .word " + std::to_string(i_val) + "\n";
        }
        output += "\n";
    }

    // 生成.text段
    output += ".text\n";
    
    // 先输出main函数
    for (const auto &[name, func] : functions) {
        if (name == "@main") {
            output += func->to_string();
            output += "\n";
            break;
        }
    }
    
    // 再输出其他函数
    for (const auto &[name, func] : functions) {
        if (name != "@main" && !func->get_blocks().empty()) {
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

void RVModule::add_data_variable(RVGlobalVar* var) {
    data_variables.push_back(var);
}

void RVModule::add_bss_variable(RVGlobalVar* var) { bss_variables.push_back(var); }

}  // namespace backend::riscv
