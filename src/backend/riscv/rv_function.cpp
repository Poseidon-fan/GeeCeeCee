#include "rv_function.hpp"

#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <iostream>

#include "rv_basic_block.hpp"
#include "rv_instruction.hpp"
#include "rv_operand.hpp"
#include "rv_reg_info.hpp"

namespace backend::riscv {

RVFunction::Ptr RVFunction::create(std::string name) { return new RVFunction(std::move(name)); }

RVFunction::RVFunction(std::string name) : name(std::move(name)) {}

RVBasicBlock* RVFunction::new_block(const std::string &name) {
    auto* block = new RVBasicBlock(name);
    block->set_function(this);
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

void RVFunction::add_virtual_register(RVVirReg *vir_reg) {
    all_vir_reg_used.insert(vir_reg);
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
            auto &operands = inst->get_operands();
            if (operands.size() > 1) {
                for (auto it = std::next(operands.begin()); it != operands.end(); ++it) {
                    if (auto* rv_reg = dynamic_cast<RVReg*>(*it)) {
                        if (info.live_def.find(rv_reg) == info.live_def.end()) {
                            info.live_use.insert(rv_reg);
                        }
                    }
                }
            }
            if (auto *def = inst->get_def()) {
                info.live_def.insert(def);
            }
        }
        for (auto *reg : info.live_use) {
            info.live_in.insert(reg);
        }
    }
    // 2. 迭代计算 live_in/live_out
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto it = blocks.rbegin(); it != blocks.rend(); ++it) {
            auto &block = *it;
            auto &old_info = block->get_live_info();
            LinkedHashSet<RVReg*> new_live_out;
            for (const auto &succ : block->get_succs()) {
                for (const auto &reg : succ->get_live_info().live_in) {
                    new_live_out.insert(reg);
                }
            }

            LinkedHashSet<RVReg*> new_live_in;
            for (auto *reg : new_live_out) {
                new_live_in.insert(reg);
            }
            for (const auto &reg : old_info.live_def) {
                new_live_in.erase(reg);
            }
            for (const auto &reg : old_info.live_use) {
                new_live_in.insert(reg);
            }
            if (old_info.live_out != new_live_out) {
                old_info.live_out = new_live_out;
                changed = true;
            }
            old_info.live_in = new_live_in;
        }
    }
}

void RVFunction::allocate_stack_space(RVVirReg *vir_reg) {
    // 为每个虚拟寄存器分配唯一的栈空间
    stack_size += 8; // 每个寄存器占用8字节
    vir_reg2stack_offset[vir_reg] = stack_size;
}

int RVFunction::get_stack_offset(RVVirReg *vir_reg) {
    auto it = vir_reg2stack_offset.find(vir_reg);
    if (it == vir_reg2stack_offset.end()) {
        std::cerr << "Error: stack offset not found for given virtual register!" << std::endl;
        std::abort();
    }
    return it->second;
}

void RVFunction::add_spilled_register(RVVirReg *vir_reg, int offset) {
    spilled_registers[vir_reg] = offset;
    // 更新溢出栈空间大小
    int max_offset = offset + 4;  // 假设每个寄存器占用4字节
    if (max_offset > spill_stack_size) {
        spill_stack_size = max_offset;
    }
}

int RVFunction::get_spilled_offset(RVVirReg *vir_reg) const {
    auto it = spilled_registers.find(vir_reg);
    if (it != spilled_registers.end()) {
        return it->second;
    }
    return -1;  // 未找到
}

bool RVFunction::is_spilled(RVVirReg *vir_reg) const {
    return spilled_registers.find(vir_reg) != spilled_registers.end();
}

void RVFunction::remap_virtual_register(RVVirReg *new_reg, RVVirReg *old_reg) {
    // 同步 vir_reg2stack_offset
    auto it = vir_reg2stack_offset.find(old_reg);
    if (it != vir_reg2stack_offset.end()) {
        vir_reg2stack_offset[new_reg] = it->second;
        // vir_reg2stack_offset.erase(it);
    }
    // 同步溢出寄存器映射
    // auto spill_it = spilled_registers.find(old_reg);
    // if (spill_it != spilled_registers.end()) {
    //     spilled_registers[new_reg] = spill_it->second;
    //     spilled_registers.erase(spill_it);
    // }
    // 替换集合中的 old_reg 为 new_reg
    all_vir_reg_used.erase(old_reg);
    all_vir_reg_used.insert(new_reg);
}

void RVFunction::replace_virtual_register(RVVirReg *new_reg, RVVirReg *old_reg) {
    // 替换集合中的 old_reg 为 new_reg
    all_vir_reg_used.erase(old_reg);
    all_vir_reg_used.insert(new_reg);
}

RVFunction::~RVFunction() {
    for (auto block : blocks) {
        if (block) delete block;
    }
    blocks.clear();
    for (auto vir_reg : all_vir_reg_used) {
        if (vir_reg) delete vir_reg;
    }
    all_vir_reg_used.clear();
    vir_reg2stack_offset.clear();
    spilled_registers.clear();
    stack_size = 0;
    spill_stack_size = 0;
}

}  // namespace backend::riscv
