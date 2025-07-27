#include "rv_peephole.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <unordered_map>
#include <unordered_set>

#include "rv_reg_info.hpp"
#include "rv_function.hpp"
#include "log.hpp"

namespace backend::riscv {

PeepHole::PeepHole(RVModule* module) : riscv_module(module), current_function(nullptr) {}

void PeepHole::run() {
    bool is_finished = false;
    while (!is_finished) {
        is_finished = peephole();
    }
    final_peephole();
}

void PeepHole::data_flow_run() {
    loop_peephole();
    delete_useless_def();
    delete_useless_label();
    branch_optimize();
}

bool PeepHole::peephole() {
    bool is_finished = true;
    
    for (auto& [func_name, function] : riscv_module->get_functions()) {
        // 设置当前正在处理的函数
        current_function = function;
        
        // 初始化当前函数的活跃信息映射
        function->liveness_analysis();
        for (auto* block : function->get_blocks()) {
            live_info_map[block] = block->get_live_info();
        }
        
        // 正序遍历blocks
        for (auto* block : function->get_blocks()) {
            auto& instructions = block->get_insts();
            
            for (auto inst_iter = instructions.begin(); inst_iter != instructions.end(); ++inst_iter) {
                is_finished &= move_same_reg_optimize(inst_iter, instructions);
                is_finished &= addi_optimize(inst_iter, instructions);
                is_finished &= store_load_optimize(inst_iter, instructions);
                is_finished &= remove_useless_stack_fixer(inst_iter, instructions);
                is_finished &= merge_addi_sp(inst_iter, instructions, block);
            }
        }

        // 倒序遍历blocks
        for (auto block_iter = function->get_blocks().rbegin(); 
             block_iter != function->get_blocks().rend(); ++block_iter) {
            auto* block = *block_iter;
            auto& instructions = block->get_insts();
            
            for (auto inst_iter = instructions.begin(); inst_iter != instructions.end(); ++inst_iter) {
                is_finished &= move_useless_mv(inst_iter, instructions);
            }
            is_finished &= jump_optimize(function, block);
        }
    }
    return is_finished;
}

void PeepHole::final_peephole() {
    for (auto& [func_name, function] : riscv_module->get_functions()) {
        for (auto* block : function->get_blocks()) {
            auto& instructions = block->get_insts();
            if (!instructions.empty()) {
                auto last_inst = instructions.back();
                if (last_inst->get_type() == RVInstType::J) {
                    auto* target = dynamic_cast<RVLabel*>(last_inst->get_operands()[0]);
                    if (target) {
                        bool found_next = false;
                        for (auto* succ : block->get_succs()) {
                            if (succ->get_name() == target->to_string()) {
                                found_next = true;
                                break;
                            }
                        }
                        if (found_next) {
                            instructions.pop_back();
                            delete last_inst;
                        }
                    }
                }
            }
        }
    }
}

bool PeepHole::move_same_reg_optimize(std::vector<RVInstruction*>::iterator& inst_iter, 
                                       std::vector<RVInstruction*>& instructions) {
    bool finished = true;
    if (inst_iter != instructions.end() && 
        ((*inst_iter)->get_type() == RVInstType::MV || (*inst_iter)->get_type() == RVInstType::FMV_S)) {
        auto* def_reg = (*inst_iter)->get_def();
        auto uses = (*inst_iter)->get_uses();
        if (def_reg == uses[0]) {
            delete *inst_iter;
            inst_iter = instructions.erase(inst_iter);
            finished = false;
        }
    }
    return finished;
}

bool PeepHole::addi_optimize(std::vector<RVInstruction*>::iterator& inst_iter, 
                              std::vector<RVInstruction*>& instructions) {
    bool finished = true;
    if (inst_iter != instructions.end() && 
        ((*inst_iter)->get_type() == RVInstType::ADDI || (*inst_iter)->get_type() == RVInstType::ADDIW)) {
        auto operands = (*inst_iter)->get_operands();
        auto* imm = dynamic_cast<RVImmediate*>(operands[2]);
        if (imm && imm->value() == 0) {
            auto* def_reg = (*inst_iter)->get_def();
            if (def_reg == operands[1]) {
                delete *inst_iter;
                inst_iter = instructions.erase(inst_iter);
                finished = false;
            } else {
                auto* new_mv = RVMv::create(def_reg, operands[1]);
                update_be_used(new_mv);
                delete *inst_iter;
                *inst_iter = new_mv;
                finished = false;
            }
        }
    }
    return finished;
}

bool PeepHole::store_load_optimize(std::vector<RVInstruction*>::iterator& inst_iter, 
                                   std::vector<RVInstruction*>& instructions) {
    bool finished = true;
    if (inst_iter != instructions.end() && inst_iter != instructions.begin()) {
        auto prev_iter = std::prev(inst_iter);
        
        bool is_store_load = false;
        RVInstruction* store_inst = nullptr;
        RVInstruction* load_inst = nullptr;
        
        if ((*inst_iter)->get_type() == RVInstType::LD && 
            (*prev_iter)->get_type() == RVInstType::SD) {
            is_store_load = true;
            store_inst = *prev_iter;
            load_inst = *inst_iter;
        } else if ((*inst_iter)->get_type() == RVInstType::LW && 
                   (*prev_iter)->get_type() == RVInstType::SW) {
            is_store_load = true;
            store_inst = *prev_iter;
            load_inst = *inst_iter;
        }
        
        if (is_store_load) {
            auto store_ops = store_inst->get_operands();
            auto load_ops = load_inst->get_operands();
            
            if (store_ops[0] == load_ops[1] && store_ops[2] == load_ops[2]) {
                auto* new_mv = RVMv::create(load_inst->get_def(), store_ops[1]);
                update_be_used(new_mv);
                delete store_inst;
                delete load_inst;
                instructions.erase(prev_iter);
                inst_iter = instructions.erase(inst_iter);
                finished = false;
            }
        }
    }
    return finished;
}

bool PeepHole::remove_useless_stack_fixer(std::vector<RVInstruction*>::iterator& inst_iter, 
                                          std::vector<RVInstruction*>& instructions) {
    bool finished = true;
    
    // 检查当前指令是否为LI指令
    if (inst_iter != instructions.end() && (*inst_iter)->get_type() == RVInstType::LI) {
        auto operands = (*inst_iter)->get_operands();
        auto* stack_fixer = dynamic_cast<RVStackFixer*>(operands[1]);
        if (stack_fixer) {
            int aligned_offset = stack_fixer->get_aligned_offset();
            auto* def_reg = (*inst_iter)->get_def();

            // 检查下一个指令
            auto next_iter = std::next(inst_iter);
            if (next_iter != instructions.end()) {
                auto* next_inst = *next_iter;

                // 检查是否为Binary指令（ADD/SUB/ADDW/SUBW）
                if (next_inst->get_type() == RVInstType::ADD ||
                    next_inst->get_type() == RVInstType::SUB ||
                    next_inst->get_type() == RVInstType::ADDW ||
                    next_inst->get_type() == RVInstType::SUBW) {

                    auto next_operands = next_inst->get_operands();
                    // 检查是否为SP寄存器（x2）的特殊情况
                    if (next_inst->get_def() == reg_info::get_sp()) {
                        if (aligned_offset >= 2048 || aligned_offset <= -2048) {
                            return true;
                        }

                        // 处理SP寄存器的SUB操作
                        if (next_inst->get_type() == RVInstType::SUB) {
                            // 查找对应的ADD指令
                            auto node_iter = std::next(next_iter);
                            assert(dynamic_cast<RVJal*>(*node_iter) != nullptr);
                            while (node_iter != instructions.end() &&
                                   ((*node_iter)->get_type() != RVInstType::ADD ||
                                    (*node_iter)->get_def() != reg_info::get_sp())) {
                                ++node_iter;
                            }

                            if (node_iter != instructions.end() &&
                                (*node_iter)->get_type() == RVInstType::ADD &&
                                (*node_iter)->get_def() == reg_info::get_sp()) {

                                // 创建新的ADDI指令
                                auto* new_addi1 = RVAddi::create(reg_info::get_sp(),
                                                                reg_info::get_sp(),
                                                                RVImmediate::create(-aligned_offset));
                                auto* new_addi2 = RVAddi::create(reg_info::get_sp(),
                                                                reg_info::get_sp(),
                                                                RVImmediate::create(aligned_offset));

                                update_be_used(new_addi1);
                                update_be_used(new_addi2);

                                // 插入新指令并删除旧指令
                                instructions.insert(inst_iter, new_addi1);
                                delete *inst_iter;
                                inst_iter = instructions.erase(inst_iter);

                                delete *next_iter;
                                instructions.erase(next_iter);

                                instructions.insert(node_iter, new_addi2);
                                delete *node_iter;
                                instructions.erase(node_iter);

                                return false;
                            }
                        }
                    }

                    // 处理ADD指令
                    if (next_inst->get_type() == RVInstType::ADD) {
                        if (next_operands[1] == def_reg && aligned_offset < 2048 && aligned_offset >= -2048) {
                            finished = false;
                            auto* new_addi = RVAddi::create(next_inst->get_def(),
                                                           next_operands[2],
                                                           RVImmediate::create(aligned_offset));
                            update_be_used(new_addi);
                            instructions.insert(inst_iter, new_addi);
                            delete *inst_iter;
                            inst_iter = instructions.erase(inst_iter);
                            delete *next_iter;
                            instructions.erase(next_iter);
                        } else if (next_operands[2] == def_reg && aligned_offset < 2048 && aligned_offset >= -2048) {
                            finished = false;
                            auto* new_addi = RVAddi::create(next_inst->get_def(),
                                                           next_operands[1],
                                                           RVImmediate::create(aligned_offset));
                            update_be_used(new_addi);
                            instructions.insert(inst_iter, new_addi);
                            delete *inst_iter;
                            inst_iter = instructions.erase(inst_iter);
                            delete *next_iter;
                            instructions.erase(next_iter);
                        }
                    }
                    // 处理SUB指令
                    else if (next_inst->get_type() == RVInstType::SUB) {
                        if (next_operands[2] == def_reg && aligned_offset <= 2048 && aligned_offset > -2048) {
                            finished = false;
                            auto* new_addi = RVAddi::create(next_inst->get_def(),
                                                           next_operands[1],
                                                           RVImmediate::create(-aligned_offset));
                            update_be_used(new_addi);
                            instructions.insert(inst_iter, new_addi);
                            delete *inst_iter;
                            inst_iter = instructions.erase(inst_iter);
                            delete *next_iter;
                            instructions.erase(next_iter);
                        }
                    }
                    // 处理SUBW指令
                    else if (next_inst->get_type() == RVInstType::SUBW) {
                        if (next_operands[2] == def_reg && aligned_offset <= 2048 && aligned_offset > -2048) {
                            finished = false;
                            auto* new_addiw = RVAddiw::create(next_inst->get_def(),
                                                             next_operands[1],
                                                             RVImmediate::create(-aligned_offset));
                            update_be_used(new_addiw);
                            instructions.insert(inst_iter, new_addiw);
                            delete *inst_iter;
                            inst_iter = instructions.erase(inst_iter);
                            delete *next_iter;
                            instructions.erase(next_iter);
                        }
                    }
                    // 处理ADDW指令
                    else if (next_inst->get_type() == RVInstType::ADDW) {
                        if (next_operands[1] == def_reg && aligned_offset < 2048 && aligned_offset >= -2048) {
                            finished = false;
                            auto* new_addiw = RVAddiw::create(next_inst->get_def(),
                                                             next_operands[2],
                                                             RVImmediate::create(aligned_offset));
                            update_be_used(new_addiw);
                            instructions.insert(inst_iter, new_addiw);
                            delete *inst_iter;
                            inst_iter = instructions.erase(inst_iter);
                            delete *next_iter;
                            instructions.erase(next_iter);
                        } else if (next_operands[2] == def_reg && aligned_offset < 2048 && aligned_offset >= -2048) {
                            finished = false;
                            auto* new_addiw = RVAddiw::create(next_inst->get_def(),
                                                             next_operands[1],
                                                             RVImmediate::create(aligned_offset));
                            update_be_used(new_addiw);
                            instructions.insert(inst_iter, new_addiw);
                            delete *inst_iter;
                            inst_iter = instructions.erase(inst_iter);
                            delete *next_iter;
                            instructions.erase(next_iter);
                        }
                    }
                }
            }
        }
    }
    
    return finished;
}

// 合并条件前提是初步生成的后端指令中，sw\lw等指令读写内存时，只有和sp相关的指令有偏移，其余没有
bool PeepHole::merge_addi_sp(std::vector<RVInstruction*>::iterator& inst_iter, 
                              std::vector<RVInstruction*>& instructions, RVBasicBlock* block) {
    bool finished = true;
    
    // 检查当前指令是否为addi或addiw
    if (inst_iter == instructions.end()) {
        return finished;
    }
    
    auto* current_inst = *inst_iter;
    if (current_inst->get_type() != RVInstType::ADDI && current_inst->get_type() != RVInstType::ADDIW) {
        return finished;
    }
    
    // 检查定义寄存器不是sp寄存器（寄存器2）
    auto* def_reg = current_inst->get_def();
    if (!def_reg || def_reg == reg_info::get_cpu_reg(2)) {
        return finished;
    }
    
    // 检查下一条指令
    auto next_iter = std::next(inst_iter);
    if (next_iter == instructions.end()) {
        return finished;
    }
    
    auto* next_inst = *next_iter;
    auto next_type = next_inst->get_type();
    
    // 检查是否可以删除addi指令
    if (!can_delete_addi(block, next_iter, def_reg)) {
        return finished;
    }
    
    // 检查定义寄存器不等于源寄存器（避免自赋值）
    auto operands = current_inst->get_operands();
    if (def_reg == operands[1]) {
        return finished;
    }
    
    RVInstruction* new_inst = nullptr;
    auto next_operands = next_inst->get_operands();

    bool flag0 = def_reg == next_operands[0];
    bool flag1 = def_reg == next_operands[1];
    // 处理存储指令
    if (next_type == RVInstType::SW && flag0) {
        new_inst = RVSw::create(operands[1], next_operands[1], operands[2]);
    } else if (next_type == RVInstType::SD && flag0) {
        new_inst = RVSd::create(operands[1], next_operands[1], operands[2]);
    } else if (next_type == RVInstType::FSW && flag0) {
        new_inst = RVFsw::create(operands[1], next_operands[1], operands[2]);
    } else if (next_type == RVInstType::FSD && flag0) {
        new_inst = RVFsd::create(operands[1], next_operands[1], operands[2]);
    }
    // 处理加载指令
    else if (next_type == RVInstType::LW && flag1) {
        new_inst = RVLw::create(next_operands[0], operands[1], operands[2]);
    } else if (next_type == RVInstType::LD && flag1) {
        new_inst = RVLd::create(next_operands[0], operands[1], operands[2]);
    } else if (next_type == RVInstType::FLW && flag1) {
        new_inst = RVFlw::create(next_operands[0], operands[1], operands[2]);
    } else if (next_type == RVInstType::FLD && flag1) {
        new_inst = RVFld::create(next_operands[0], operands[1], operands[2]);
    }
    
    // 如果创建了新指令，则替换原来的指令
    if (new_inst != nullptr) {
        finished = false;
        
        // 删除原来的两条指令
        delete current_inst;
        delete next_inst;
        
        // 替换当前指令为新指令
        *inst_iter = new_inst;
        
        // 删除下一条指令
        instructions.erase(next_iter);
    }
    
    return finished;
}

bool PeepHole::move_useless_mv(std::vector<RVInstruction*>::iterator& inst_iter,
                                      std::vector<RVInstruction*>& instructions) {
    bool finished = true;
    if (inst_iter != instructions.end() && 
        ((*inst_iter)->get_type() == RVInstType::MV || (*inst_iter)->get_type() == RVInstType::FMV_S)) {
        
        auto* def_reg = (*inst_iter)->get_def();
        auto operands = (*inst_iter)->get_operands();
        if (def_reg == operands[1]) {
            delete *inst_iter;
            inst_iter = instructions.erase(inst_iter);
            finished = false;
        }
        
        if (inst_iter != instructions.begin()) {
            auto prev_iter = std::prev(inst_iter);
            if (((*prev_iter)->get_type() == RVInstType::MV || (*inst_iter)->get_type() == RVInstType::FMV_S) &&
                (*prev_iter)->get_def() == def_reg) {
                delete *prev_iter;
                instructions.erase(prev_iter);
                finished = false;
            }
        }
    }
    return finished;
}

bool PeepHole::jump_optimize(RVFunction* function, RVBasicBlock* block) {
    // 简化实现，优化跳转指令
    return true;
}

void PeepHole::loop_peephole() {
    for (auto& [func_name, function] : riscv_module->get_functions()) {
        for (auto* block : function->get_blocks()) {
            auto& instructions = block->get_insts();
            
            // 消除多余的li指令
            for (auto inst_iter = instructions.begin(); inst_iter != instructions.end(); ++inst_iter) {
                if ((*inst_iter)->get_type() == RVInstType::LI) {
                    auto* def_reg = (*inst_iter)->get_def();
                    if (auto* vir_reg = dynamic_cast<RVVirReg*>(def_reg)) {
                        auto operands = (*inst_iter)->get_operands();
                        if (auto* imm = dynamic_cast<RVImmediate*>(operands[1])) {
                            // 查找后续相同的li指令
                            for (auto next_iter = std::next(inst_iter);
                                 next_iter != instructions.end(); ++next_iter) {
                                if ((*next_iter)->get_type() == RVInstType::LI && dynamic_cast<RVVirReg*>((*next_iter)->get_def())) {
                                    auto next_ops = (*next_iter)->get_operands();
                                    auto* next_imm = dynamic_cast<RVImmediate*>(next_ops[1]);
                                    if (next_imm && next_imm->value() == imm->value()) {
                                        // 替换使用
                                        auto* next_def = (*next_iter)->get_def();
                                        for (auto* use_inst : next_def->get_graph_uses()) {
                                            use_inst->replace_regs(next_def, vir_reg);
                                        }
                                        delete *next_iter;
                                        instructions.erase(next_iter);
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

void PeepHole::delete_useless_def() {
    for (auto& [func_name, function] : riscv_module->get_functions()) {
        for (auto* block : function->get_blocks()) {
            auto& instructions = block->get_insts();
            
            for (auto inst_iter = instructions.begin(); inst_iter != instructions.end(); ++inst_iter) {
                auto* def_reg = (*inst_iter)->get_def();
                if (def_reg && dynamic_cast<RVVirReg*>(def_reg)) {
                    if (def_reg->get_graph_uses().empty()) {
                        delete *inst_iter;
                        inst_iter = instructions.erase(inst_iter);
                    }
                }
            }
        }
    }
}

void PeepHole::delete_useless_label() {
    // TODO: 实现无用标签的删除
}

void PeepHole::branch_optimize() {
    // 简化实现，优化分支指令
}

void PeepHole::update_be_used(RVInstruction* inst) {
    for (auto* operand : inst->get_operands()) {
        if (dynamic_cast<RVReg*>(operand)) operand->add_graph_use(inst);
    }
}

void PeepHole::delete_be_used(RVInstruction* inst) {
    for (auto* operand : inst->get_operands()) {
        operand->remove_graph_use(inst);
    }
}

bool PeepHole::can_delete_addi(RVBasicBlock* block, std::vector<RVInstruction*>::iterator inst_iter, RVReg* reg) {
    // 优先对当前块进行遍历
    auto* current_inst = *inst_iter;
    if (current_inst->get_type() == RVInstType::LW || 
        current_inst->get_type() == RVInstType::LD ||
        current_inst->get_type() == RVInstType::FLW || 
        current_inst->get_type() == RVInstType::FLD) {
        if (current_inst->get_def() == reg) {
            return true;
        }
    }
    
    // 遍历当前指令之后的指令
    auto after_iter = inst_iter;
    ++after_iter;
    while (after_iter != block->get_insts().end()) {
        auto* after_inst = *after_iter;
        
        // 检查操作数中是否使用了该寄存器
        for (auto* use : after_inst->get_uses()) {
            if (use == reg) {
                return false;
            }
        }
        
        // 检查是否定义了该寄存器
        auto def_regs = get_def_reg(after_inst);
        for (auto* def_reg : def_regs) {
            if (def_reg == reg) {
                return true;
            }
        }
        
        ++after_iter;
    }
    
    // 如果寄存器不在受影响的寄存器集合中，检查live_out
    if (influenced_reg.find(reg) == influenced_reg.end()) {
        return block->get_live_info().live_out.find(reg) == block->get_live_info().live_out.end();
    }
    
    // 对一级子孙进行遍历
    for (auto* succ_block : block->get_succs()) {
        auto after_iter = succ_block->get_insts().begin();
        while (after_iter != succ_block->get_insts().end()) {
            auto* after_inst = *after_iter;
            
            // 检查操作数中是否使用了该寄存器
            for (auto* use : after_inst->get_uses()) {
                if (use == reg) {
                    return false;
                }
            }
            
            // 检查是否定义了该寄存器
            auto def_regs = get_def_reg(after_inst);
            bool found_def = false;
            for (auto* def_reg : def_regs) {
                if (def_reg == reg) {
                    found_def = true;
                    break;
                }
            }
            if (found_def) {
                break;
            }
            
            ++after_iter;
        }
    }
    
    // 重新进行活跃性分析，只分析当前函数
    current_function->liveness_analysis();
    for (auto* block : current_function->get_blocks()) {
        live_info_map[block] = block->get_live_info();
    }

    // TODO: influenced_reg.clear();
    
    return block->get_live_info().live_out.find(reg) == block->get_live_info().live_out.end();
}

std::unordered_set<RVPhyReg*> PeepHole::get_def_reg(RVInstruction* inst) {
    std::unordered_set<RVPhyReg*> ret;
    
    if (inst->get_type() != RVInstType::JAL) {
        if (auto* def_reg = inst->get_def()) {
            // 如果是物理寄存器，直接添加
            if (auto* phy_reg = dynamic_cast<RVPhyReg*>(def_reg)) {
                ret.insert(phy_reg);
            }
            // Todo
            // 如果是虚拟寄存器，需要找到对应的物理寄存器
            // 这里简化处理，暂时不处理虚拟寄存器的情况
        }
    } else {
        // JAL指令会修改多个寄存器
        std::vector<int> cpu_regs = {1, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};
        std::vector<int> fpu_regs = {0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};
        
        for (int reg_id : cpu_regs) {
            ret.insert(reg_info::get_cpu_reg(reg_id));
        }
        for (int reg_id : fpu_regs) {
            ret.insert(reg_info::get_fpu_reg(reg_id));
        }
    }
    
    return ret;
}

bool PeepHole::ok2_move(std::vector<RVInstruction*>::iterator cmp_iter, 
                         std::vector<RVInstruction*>::iterator br_iter,
                         RVOperand* op1, RVOperand* op2, 
                         std::vector<RVInstruction*>& instructions) {
    // 在同一个块内，且中间无其他节点 defReg 为cmp_iter的Op
    auto ins_iter = cmp_iter;
    while (ins_iter != instructions.end()) {
        ++ins_iter;
        if (ins_iter == br_iter) {
            return true;
        } else {
            auto* inst = *ins_iter;
            auto* def_reg = inst->get_def();
            if (def_reg == op1 || def_reg == op2) {
                return false;
            }
        }
    }
    return false;
}

void PeepHole::dump() {
    std::ofstream out("rv_peephole.s");
    if (out.is_open()) {
        out << riscv_module->to_string();
        out.close();
    }
}

void PeepHole::data_flow_dump() {
    std::ofstream out("rv_DataFlowPeephole.s");
    if (out.is_open()) {
        out << riscv_module->to_string();
        out.close();
    }
}

}  // namespace backend::riscv 