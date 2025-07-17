#ifndef GEECEECEE_RV_FUNCTION_HPP
#define GEECEECEE_RV_FUNCTION_HPP

#pragma once
#include <list>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

#include "rv_basic_block.hpp"

namespace backend::riscv {

class RVVirReg;  // Forward declaration

class RVFunction /*: public std::enable_shared_from_this<RVFunction>*/ {
public:
    using Ptr = RVFunction*;

    static Ptr create(std::string name);
    std::string to_string() const;

    RVBasicBlock* new_block(const std::string &name);
    const std::string &get_name() const { return name; }
    const std::list<RVBasicBlock*> &get_blocks() const { return blocks; }

    int alloc_stack(int size);
    int get_stack_size() const { return stack_size; }
    void set_stack_size(int size) { stack_size = size; }

    // Virtual register management
    void add_virtual_register(RVVirReg *vir_reg);
    const std::unordered_set<RVVirReg *> &get_all_vir_reg_used() const { return all_vir_reg_used; }

    // Virtual register index management
    int get_next_vreg_index() { return next_vreg_index++; }

    // Stack space management for spilled registers
    void allocate_stack_space(RVVirReg *vir_reg);
    int get_stack_offset(RVVirReg *vir_reg);
    
    // 栈溢出寄存器管理
    void add_spilled_register(RVVirReg *vir_reg, int offset);
    int get_spilled_offset(RVVirReg *vir_reg) const;
    bool is_spilled(RVVirReg *vir_reg) const;
    int get_spill_stack_size() const { return spill_stack_size; }
    void set_spill_stack_size(int size) { spill_stack_size = size; }
    int get_total_stack_size() const { return stack_size + spill_stack_size; }

    // Virtual register remapping
    void remap_virtual_register(RVVirReg *new_reg, RVVirReg *old_reg);
    void replace_virtual_register(RVVirReg *new_reg,
                                  RVVirReg *old_reg);

    // 活跃信息分析
    void liveness_analysis();

    ~RVFunction(); // Destructor

private:
    explicit RVFunction(std::string name);

    std::string name;
    std::list<RVBasicBlock*> blocks;
    int stack_size = 0;
    int spill_stack_size = 0;  // 溢出寄存器占用的栈空间
    std::unordered_set<RVVirReg *> all_vir_reg_used; // 新增
    int next_vreg_index = 0;
    std::unordered_map<RVVirReg *, int> spilled_registers;  // 溢出寄存器映射
    std::unordered_map<RVVirReg *, int> vir_reg2stack_offset; // 虚拟寄存器到栈偏移的映射
};

}  // namespace backend::riscv

#endif
