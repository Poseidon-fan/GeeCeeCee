#include "rv_module.hpp"

namespace backend::riscv {

RVFunction::Ptr RVModule::new_function(const std::string& name) {
    auto func = RVFunction::create(name);
    functions[name] = func;
    return func;
}

std::string RVModule::emit() const {
    std::string output;
    
    // 生成汇编头部
    output += ".text\n";
    output += ".global _start\n\n";
    
    // 生成所有函数
    for (const auto& [name, func] : functions) {
        output += func->to_string();
        output += "\n";
    }
    
    return output;
}

RVFunction::Ptr RVModule::get_function(const std::string& name) const {
    auto it = functions.find(name);
    if (it != functions.end()) {
        return it->second;
    }
    return nullptr;
}

const std::unordered_map<std::string, RVFunction::Ptr>& RVModule::get_functions() const {
    return functions;
}

} // namespace backend::riscv 