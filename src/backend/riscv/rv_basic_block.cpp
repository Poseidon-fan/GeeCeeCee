#include "rv_basic_block.hpp"

#include <unordered_set>
#include <utility>

#include "rv_function.hpp"
#include "rv_instruction.hpp"

namespace backend::riscv {

RVBasicBlock::RVBasicBlock(std::string l) : name(std::move(l)), function(nullptr) {}

RVBasicBlock::~RVBasicBlock() {
    delete_all_insts();
    // preds/succs 只存指针，不负责释放
    preds.clear();
    succs.clear();
}

void RVBasicBlock::add_inst(RVInstruction* inst) {
    instructions.push_back(inst);
    // 更新use-def信息
    for (auto* use : inst->get_operands()) {
        use->add_use(inst);
    }
    // 新增：处理def信息
    if (auto* def = inst->get_def()) {
        def->add_use(inst);
    }
}

void RVBasicBlock::add_pred(RVBasicBlock* block) { preds.push_back(block); }

void RVBasicBlock::add_succ(RVBasicBlock* block) { succs.push_back(block); }

RVLabel* RVBasicBlock::get_label() const { return RVLabel::create(name); }

std::string RVBasicBlock::to_string() const {
    std::string output;

    // 如果有标签，输出标签
    if (!name.empty()) {
        output += name + ":\n";
    }

    // 输出所有指令
    for (auto* inst : instructions) {
        // 特殊处理 epilogue 指令
        if (inst->get_type() == RVInstType::EPILOGUE) {
            // 获取函数对象
            auto* function = get_function();
            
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
    for (auto* reg : live_info.live_use) out += reg->to_string() + " ";
    out += "\n# live_def: ";
    for (auto* reg : live_info.live_def) out += reg->to_string() + " ";
    out += "\n# live_in: ";
    for (auto* reg : live_info.live_in) out += reg->to_string() + " ";
    out += "\n# live_out: ";
    for (auto* reg : live_info.live_out) out += reg->to_string() + " ";
    out += "\n";
    return out;
}

void RVBasicBlock::set_function(RVFunction* func) {
    function = func;
}

RVFunction* RVBasicBlock::get_function() const {
    return function;
}

void RVBasicBlock::delete_all_insts() {
    for (auto* inst : instructions) {
        delete inst;
    }
    instructions.clear();
}
void RVBasicBlock::delete_all_operands() {
    // 如果有操作数容器，遍历delete
    // 示例：for (auto op : operands) { delete op; }
}
void RVBasicBlock::delete_all_virtual_registers() {
    // 如果有虚拟寄存器容器，遍历delete
    // 示例：for (auto vreg : vir_regs) { delete vreg; }
}

}  // namespace backend::riscv
