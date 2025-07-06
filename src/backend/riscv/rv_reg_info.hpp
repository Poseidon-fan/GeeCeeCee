#ifndef GEECEECEE_RV_REG_INFO_HPP
#define GEECEECEE_RV_REG_INFO_HPP

#pragma once
#include <memory>

#include "rv_operand.hpp"

namespace backend::riscv::reg_info {

// Accessors for special purpose registers
RVRegister::Ptr get_zero();  // x0
RVRegister::Ptr get_ra();    // x1, return address
RVRegister::Ptr get_sp();    // x2, stack pointer
RVRegister::Ptr get_gp();    // x3, global pointer
RVRegister::Ptr get_tp();    // x4, thread pointer

// Accessors for argument registers (a0-a7)
RVRegister::Ptr get_arg_reg(int index);
RVRegister::Ptr get_float_arg_reg(int index);

// Accessors for general CPU and FPU registers
RVRegister::Ptr get_cpu_reg(int index);
RVRegister::Ptr get_fpu_reg(int index);

// Property queries based on RISC-V ABI
bool is_caller_saved(int phys_id);
bool is_callee_saved(int phys_id);

bool is_float_caller_saved(int phys_id);
bool is_float_callee_saved(int phys_id);

// Get all CPU and FPU registers
std::vector<RVRegister::Ptr> get_all_cpu_regs();
std::vector<RVRegister::Ptr> get_all_fpu_regs();

}  // namespace backend::riscv::reg_info

#endif  // GEECEECEE_RV_REG_INFO_HPP
