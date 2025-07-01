#include "rv_basic_block.hpp"

namespace backend::riscv {

RVBasicBlock::Ptr RVBasicBlock::create(std::string label) {
    return Ptr(new RVBasicBlock(std::move(label)));
}

std::string RVBasicBlock::to_string() const {
    std::string output;
    
    // 如果有标签，输出标签
    if (!name.empty()) {
        output += name + ":\n";
    }
    
    // 输出所有指令
    for (const auto& inst : instructions) {
        output += "    " + inst->to_string() + "\n";
    }
    
    return output;
}

} // namespace backend::riscv 