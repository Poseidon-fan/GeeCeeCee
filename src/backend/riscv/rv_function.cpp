#include "rv_function.hpp"

namespace backend::riscv {

RVFunction::Ptr RVFunction::create(std::string name) {
    return Ptr(new RVFunction(std::move(name)));
}

RVBasicBlock::Ptr RVFunction::new_block(std::string label) {
    auto block = RVBasicBlock::create(std::move(label));
    blocks.push_back(block);
    return block;
}

std::string RVFunction::to_string() const {
    std::string output;
    
    // 函数标签
    output += ".globl " + func_name + "\n";
    output += func_name + ":\n";
    
    // 生成所有基本块
    for (const auto& block : blocks) {
        output += block->to_string();
    }
    
    return output;
}

} // namespace backend::riscv 