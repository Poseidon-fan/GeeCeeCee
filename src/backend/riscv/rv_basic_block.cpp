#include "rv_basic_block.hpp"

#include <unordered_set>
#include <utility>

namespace backend::riscv {

RVBasicBlock::Ptr RVBasicBlock::create(std::string label) { return Ptr(new RVBasicBlock(std::move(label))); }

void RVBasicBlock::add_inst(const RVInstPtr &inst) {
    instructions.push_back(inst);
    // 更新use-def信息
    for (const auto &use : inst->get_uses()) {
        use->add_use(inst);
    }
    // 新增：处理def信息
    if (auto def = inst->get_def()) {
        def->add_use(inst);
    }
}

void RVBasicBlock::add_pred(const Ptr &block) { preds.push_back(block); }

void RVBasicBlock::add_succ(const Ptr &block) { succs.push_back(block); }

std::shared_ptr<RVLabel> RVBasicBlock::get_label() const { return RVLabel::create(name); }

std::string RVBasicBlock::to_string() const {
    std::string output;

    // 如果有标签，输出标签
    if (!name.empty()) {
        output += name + ":\n";
    }

    // 输出所有指令
    for (const auto &inst : instructions) {
        output += "    " + inst->to_string() + "\n";
    }

    return output;
}

std::string RVBasicBlock::dump() const {
    std::string out = to_string();
    // 输出活跃信息（可选，便于调试）
    out += "# live_use: ";
    for (const auto &reg : live_info.live_use) out += reg->to_string() + " ";
    out += "\n# live_def: ";
    for (const auto &reg : live_info.live_def) out += reg->to_string() + " ";
    out += "\n# live_in: ";
    for (const auto &reg : live_info.live_in) out += reg->to_string() + " ";
    out += "\n# live_out: ";
    for (const auto &reg : live_info.live_out) out += reg->to_string() + " ";
    out += "\n";
    return out;
}

}  // namespace backend::riscv
