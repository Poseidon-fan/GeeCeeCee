#include "rv_basic_block.hpp"
#include <utility>

namespace backend::riscv {

RVBasicBlock::Ptr RVBasicBlock::create(std::string label) {
    return Ptr(new RVBasicBlock(std::move(label)));
}

void RVBasicBlock::add_inst(const RVInstPtr& inst) {
    instructions.push_back(inst);
    // 更新use-def信息
    for (const auto& use : inst->get_uses()) {
        use->add_use(inst);
    }
    // TODO: 目前没有处理def
}

void RVBasicBlock::add_pred(const Ptr& block) {
    preds.push_back(block);
}

void RVBasicBlock::add_succ(const Ptr& block) {
    succs.push_back(block);
}

std::shared_ptr<RVLabel> RVBasicBlock::get_label() const {
    return RVLabel::create(name);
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

std::string RVBasicBlock::dump() const {
    return to_string();
}

} // namespace backend::riscv 