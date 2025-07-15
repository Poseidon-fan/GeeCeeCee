#ifndef GEECEECEE_RV_REG_INFO_HPP
#define GEECEECEE_RV_REG_INFO_HPP

#pragma once
// #include <memory> // 删除此行
#include <vector>

#include "rv_operand.hpp"

namespace backend::riscv::reg_info {

// Accessors for special purpose registers
RVRegister* get_zero();  // x0
RVRegister* get_ra();    // x1, return address
RVRegister* get_sp();    // x2, stack pointer
RVRegister* get_gp();    // x3, global pointer
RVRegister* get_tp();    // x4, thread pointer

// Accessors for argument registers (a0-a7)
RVRegister* get_arg_reg(int index);
RVRegister* get_float_arg_reg(int index);

// Accessors for general CPU and FPU registers
RVRegister* get_cpu_reg(int index);
RVRegister* get_fpu_reg(int index);

// Property queries based on RISC-V ABI
bool is_caller_saved(int phys_id);
bool is_callee_saved(int phys_id);

bool is_float_caller_saved(int phys_id);
bool is_float_callee_saved(int phys_id);

// Get all CPU and FPU registers
std::vector<RVRegister*> get_all_cpu_regs();
std::vector<RVRegister*> get_all_fpu_regs();

// 新增：释放所有静态分配的寄存器
void free_all_regs();

}  // namespace backend::riscv::reg_info

#endif  // GEECEECEE_RV_REG_INFO_HPP
