#ifndef GEECEECEE_RV_PEEPHOLE_HPP
#define GEECEECEE_RV_PEEPHOLE_HPP

#pragma once
#include <unordered_set>
#include <vector>
#include <memory>

#include "rv_module.hpp"
#include "rv_basic_block.hpp"
#include "rv_instruction.hpp"
#include "rv_operand.hpp"
#include "rv_reg_info.hpp"
#include "rv_function.hpp"

namespace backend::riscv {

class PeepHole {
public:
    explicit PeepHole(RVModule* module);
    ~PeepHole() = default;

    // 主优化函数
    void run();
    
    // 数据流优化函数
    void data_flow_run();
    
    // 最终窥孔优化
    void final_peephole();

private:
    RVModule* riscv_module;
    
    // 当前正在处理的函数
    RVFunction* current_function;
    
    // 活跃信息映射
    std::unordered_map<RVBasicBlock*, BlockLiveInfo> live_info_map;
    
    // 受影响的寄存器集合
    std::unordered_set<RVReg*> influenced_reg;
    
    // 主要的窥孔优化函数
    bool peephole();
    
    // 各种具体的优化函数
    bool move_same_reg_optimize(std::vector<RVInstruction*>::iterator& inst_iter, 
                                std::vector<RVInstruction*>& instructions);
    bool addi_optimize(std::vector<RVInstruction*>::iterator& inst_iter, 
                       std::vector<RVInstruction*>& instructions);
    bool store_load_optimize(std::vector<RVInstruction*>::iterator& inst_iter, 
                             std::vector<RVInstruction*>& instructions);
    bool remove_useless_stack_fixer(std::vector<RVInstruction*>::iterator& inst_iter, 
                                   std::vector<RVInstruction*>& instructions);
    bool merge_addi_sp(std::vector<RVInstruction*>::iterator& inst_iter, 
                       std::vector<RVInstruction*>& instructions, RVBasicBlock* block);
    bool move_useless_mv(std::vector<RVInstruction*>::iterator& inst_iter, 
                               std::vector<RVInstruction*>& instructions);
    bool jump_optimize(RVFunction* function, RVBasicBlock* block);
    
    // 数据流优化相关函数
    void loop_peephole();
    void delete_useless_def();
    void delete_useless_label();
    void branch_optimize();
    
    // 辅助函数
    void update_be_used(RVInstruction* inst);
    void delete_be_used(RVInstruction* inst);
    bool can_delete_addi(RVBasicBlock* block, std::vector<RVInstruction*>::iterator inst_iter, RVReg* reg);
    std::unordered_set<RVPhyReg*> get_def_reg(RVInstruction* inst);
    bool ok2_move(std::vector<RVInstruction*>::iterator cmp_iter, 
                  std::vector<RVInstruction*>::iterator br_iter,
                  RVOperand* op1, RVOperand* op2, 
                  std::vector<RVInstruction*>& instructions);
    
    // 输出函数
    void dump();
    void data_flow_dump();
};

}  // namespace backend::riscv

#endif  // GEECEECEE_RV_PEEPHOLE_HPP 