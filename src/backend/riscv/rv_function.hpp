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

class RVVirtualRegister;  // Forward declaration

class RVFunction : public std::enable_shared_from_this<RVFunction> {
public:
    using Ptr = std::shared_ptr<RVFunction>;

    static Ptr create(std::string name);
    std::string to_string() const;

    RVBasicBlock::Ptr new_block(const std::string &name);
    const std::string &get_name() const { return name; }
    const std::list<RVBasicBlock::Ptr> &get_blocks() const { return blocks; }

    int alloc_stack(int size);
    int get_stack_size() const { return stack_size; }
    void set_stack_size(int size) { stack_size = size; }

    // Virtual register management
    void add_virtual_register(std::shared_ptr<RVVirtualRegister> vir_reg);
    const std::unordered_set<std::shared_ptr<RVVirtualRegister>> &get_all_vir_reg_used() const { return all_vir_reg_used; }

    // Virtual register index management
    int get_next_vreg_index() { return next_vreg_index++; }

    // Stack space management for spilled registers
    void allocate_stack_space(std::shared_ptr<RVVirtualRegister> vir_reg);
    int get_stack_offset(std::shared_ptr<RVVirtualRegister> vir_reg);
    
    // 栈溢出寄存器管理
    void add_spilled_register(std::shared_ptr<RVVirtualRegister> vir_reg, int offset);
    int get_spilled_offset(std::shared_ptr<RVVirtualRegister> vir_reg) const;
    bool is_spilled(std::shared_ptr<RVVirtualRegister> vir_reg) const;
    int get_spill_stack_size() const { return spill_stack_size; }
    void set_spill_stack_size(int size) { spill_stack_size = size; }
    int get_total_stack_size() const { return stack_size + spill_stack_size; }

    // Virtual register remapping
    void remap_virtual_register(std::shared_ptr<RVVirtualRegister> new_reg, std::shared_ptr<RVVirtualRegister> old_reg);
    void replace_virtual_register(std::shared_ptr<RVVirtualRegister> new_reg,
                                  std::shared_ptr<RVVirtualRegister> old_reg);

    // 活跃信息分析
    void liveness_analysis();

private:
    explicit RVFunction(std::string name);

    std::string name;
    std::list<RVBasicBlock::Ptr> blocks;
    int stack_size = 0;
    int spill_stack_size = 0;  // 溢出寄存器占用的栈空间
    std::unordered_set<std::shared_ptr<RVVirtualRegister>> all_vir_reg_used; // 新增
    int next_vreg_index = 0;
    std::unordered_map<std::shared_ptr<RVVirtualRegister>, int> spilled_registers;  // 溢出寄存器映射
    std::unordered_map<std::shared_ptr<RVVirtualRegister>, int> vir_reg2stack_offset; // 虚拟寄存器到栈偏移的映射
};

}  // namespace backend::riscv

#endif
