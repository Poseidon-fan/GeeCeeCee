#include "rv_basic_block.hpp"

#include <unordered_set>
#include <utility>

#include "rv_function.hpp"
#include "rv_instruction.hpp"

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
        // 特殊处理 epilogue 指令
        if (inst->get_type() == RVInstType::EPILOGUE) {
            // 获取函数对象
            auto function = get_function();
            
            if (function) {
                // 计算最终的栈大小（包含寄存器溢出分配的空间）
                int total_stack_size = function->get_total_stack_size();
                int real_stack_size = (total_stack_size + 15) / 16 * 16;
                real_stack_size += 4; // 给ra分配!!
                
                if (real_stack_size > 0) {
                    output += "\tlw\tra, " + std::to_string(real_stack_size - 4) + "(sp)\n";
                    output += "\taddi\tsp, sp, " + std::to_string(real_stack_size) + "\n";
                }
            }
        } else {
            output += "\t" + inst->to_string() + "\n";
        }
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

void RVBasicBlock::set_function(std::shared_ptr<RVFunction> func) {
    function = func;
}

std::shared_ptr<RVFunction> RVBasicBlock::get_function() const {
    return function.lock();
}

}  // namespace backend::riscv
