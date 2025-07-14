#include "rv_function.hpp"

#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "rv_basic_block.hpp"
#include "rv_instruction.hpp"
#include "rv_operand.hpp"
#include "rv_reg_info.hpp"

namespace backend::riscv {

RVFunction::Ptr RVFunction::create(std::string name) { return Ptr(new RVFunction(std::move(name))); }

RVFunction::RVFunction(std::string name) : name(std::move(name)) {}

RVBasicBlock::Ptr RVFunction::new_block(const std::string &name) {
    auto block = RVBasicBlock::create(name);
    block->set_function(shared_from_this());
    blocks.push_back(block);
    return block;
}

std::string RVFunction::to_string() const {
    std::string ret;
    
    // Remove @ symbol from function name for assembly output
    std::string asm_name = name;
    if (!asm_name.empty() && asm_name[0] == '@') {
        asm_name = asm_name.substr(1);
    }
    
    ret += ".align\t1\n";
    ret += ".globl " + asm_name + "\n";
    ret += asm_name + ":\n";

    // Prologue
    auto sp = reg_info::get_sp();
    auto ra = reg_info::get_ra();
    // 16-byte alignment - 使用总栈帧大小（包括溢出寄存器空间）
    int total_stack_size = get_total_stack_size();
    int real_stack_size = (total_stack_size + 15) / 16 * 16;
    real_stack_size += 4; // 给ra分配!!!
    if (real_stack_size > 0) {
        ret += "\taddi\tsp, sp, " + std::to_string(-real_stack_size) + "\n";
        // save return address
        ret += "\tsw\tra, " + std::to_string(real_stack_size - 4) + "(sp)\n";
    }

    for (const auto &block : blocks) {
        ret += block->to_string();
    }

    return ret;
}

int RVFunction::alloc_stack(int size) {
    int old_size = stack_size;
    stack_size += size;
    return old_size;
}

void RVFunction::add_virtual_register(std::shared_ptr<RVVirtualRegister> vir_reg) {
    all_vir_reg_used.insert(std::move(vir_reg));
}

void RVFunction::liveness_analysis() {
    // 1. 初始化 live_use/live_def
    for (const auto &block : blocks) {
        auto &info = block->get_live_info();
        info.live_use.clear();
        info.live_def.clear();
        info.live_in.clear();
        info.live_out.clear();
        for (const auto &inst : block->get_insts()) {
            for (const auto &reg : inst->get_uses()) {
                if (info.live_def.find(reg) == info.live_def.end()) {
                    info.live_use.insert(reg);
                }
            }
            if (auto def = inst->get_def()) {
                info.live_def.insert(def);
            }
        }
        info.live_in = info.live_use;
    }
    // 2. 迭代计算 live_in/live_out
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto it = blocks.rbegin(); it != blocks.rend(); ++it) {
            auto &block = *it;
            auto &info = block->get_live_info();
            std::unordered_set<std::shared_ptr<RVRegister>> new_live_out;
            for (const auto &succ : block->get_succs()) {
                for (const auto &reg : succ->get_live_info().live_in) {
                    new_live_out.insert(reg);
                }
            }
            std::unordered_set<std::shared_ptr<RVRegister>> new_live_in = new_live_out;
            for (const auto &reg : info.live_def) {
                new_live_in.erase(reg);
            }
            for (const auto &reg : info.live_use) {
                new_live_in.insert(reg);
            }
            if (info.live_out != new_live_out) {
                info.live_out = new_live_out;
                changed = true;
            }
            if (info.live_in != new_live_in) {
                info.live_in = new_live_in;
                changed = true;
            }
        }
    }
}

void RVFunction::allocate_stack_space(std::shared_ptr<RVVirtualRegister> vir_reg) {
    // 为溢出寄存器分配栈空间
    int offset = stack_size;
    stack_size += 8;  // 假设每个寄存器占用8字节
    // 这里可以添加一个映射来记录虚拟寄存器到栈偏移的映射
    // 暂时简化处理
}

int RVFunction::get_stack_offset(std::shared_ptr<RVVirtualRegister> vir_reg) {
    // 简化实现：假设所有虚拟寄存器都有相同的偏移
    // 实际应该维护一个映射表
    return 0;  // 临时返回0
}

void RVFunction::add_spilled_register(std::shared_ptr<RVVirtualRegister> vir_reg, int offset) {
    spilled_registers[vir_reg] = offset;
    // 更新溢出栈空间大小
    int max_offset = offset + 4;  // 假设每个寄存器占用4字节
    if (max_offset > spill_stack_size) {
        spill_stack_size = max_offset;
    }
}

int RVFunction::get_spilled_offset(std::shared_ptr<RVVirtualRegister> vir_reg) const {
    auto it = spilled_registers.find(vir_reg);
    if (it != spilled_registers.end()) {
        return it->second;
    }
    return -1;  // 未找到
}

bool RVFunction::is_spilled(std::shared_ptr<RVVirtualRegister> vir_reg) const {
    return spilled_registers.find(vir_reg) != spilled_registers.end();
}

void RVFunction::remap_virtual_register(std::shared_ptr<RVVirtualRegister> new_reg,
                                        std::shared_ptr<RVVirtualRegister> old_reg) {
    // 替换集合中的 old_reg 为 new_reg
    all_vir_reg_used.erase(old_reg);
    all_vir_reg_used.insert(new_reg);
}

void RVFunction::replace_virtual_register(std::shared_ptr<RVVirtualRegister> new_reg,
                                          std::shared_ptr<RVVirtualRegister> old_reg) {
    // 替换集合中的 old_reg 为 new_reg
    all_vir_reg_used.erase(old_reg);
    all_vir_reg_used.insert(new_reg);
}

}  // namespace backend::riscv
