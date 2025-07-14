#ifndef GEECEECEE_RV_TRANSLATOR_HPP
#define GEECEECEE_RV_TRANSLATOR_HPP

#pragma once
#include <memory>
#include <unordered_map>

#include "../../ir/mod.hpp"
#include "rv_module.hpp"
#include "rv_operand.hpp"
#include "rv_basic_block.hpp"

namespace backend::riscv {

class RVTranslator {
public:
    static RVModule::Ptr translate(ir::Module *ir_module);

private:
    explicit RVTranslator(ir::Module *ir_mod) : ir_module(ir_mod) {}

    RVModule::Ptr run();
    void translate_function(std::shared_ptr<ir::Function> ir_func);
    void translate_basic_block(std::shared_ptr<ir::BasicBlock> ir_bb, RVBasicBlock::Ptr rv_bb);
    void translate_instruction(std::shared_ptr<ir::Instruction> ir_inst, RVBasicBlock::Ptr rv_bb);

    // 操作数获取和寄存器分配
    std::shared_ptr<RVOperand> get_operand(RVBasicBlock::Ptr bb, std::shared_ptr<ir::Value> ir_value);
    std::shared_ptr<RVOperand> get_reg_only_from_value(RVBasicBlock::Ptr bb, std::shared_ptr<ir::Value> ir_value);
    std::shared_ptr<RVOperand> get_reg_or_imm_from_value(RVBasicBlock::Ptr bb, std::shared_ptr<ir::Value> ir_value, bool _2048_flag);
    std::shared_ptr<RVVirtualRegister> get_res_reg(std::shared_ptr<ir::Instruction> inst, RVVirtualRegister::RegType reg_type);
    std::shared_ptr<RVVirtualRegister> get_new_vir_reg(RVVirtualRegister::RegType reg_type);
    std::shared_ptr<RVOperand> allocate_register();
    std::shared_ptr<RVOperand> allocate_fregister();
    std::shared_ptr<RVVirtualRegister> allocate_virtual_register(RVVirtualRegister::RegType reg_type);
    std::string get_label_name(std::shared_ptr<ir::BasicBlock> bb);

    // 二元操作翻译方法
    void translate_binary_op(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_add(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_sub(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_mul(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_div(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_mod(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_and(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_or(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_xor(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_fbin(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);

    // 其他翻译方法
    void translate_unary_op(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_phi(std::shared_ptr<ir::Phi> phi, RVBasicBlock::Ptr bb);
    void translate_load(std::shared_ptr<ir::Load> load, RVBasicBlock::Ptr bb);
    void translate_store(std::shared_ptr<ir::Store> store, RVBasicBlock::Ptr bb);
    void translate_icmp(std::shared_ptr<ir::ICmp> icmp, RVBasicBlock::Ptr bb);
    void translate_fcmp(std::shared_ptr<ir::FCmp> fcmp, RVBasicBlock::Ptr bb);
    void translate_br(const std::shared_ptr<ir::Br> &br, const RVBasicBlock::Ptr &bb);
    void translate_ret(const std::shared_ptr<ir::Ret> &ret, RVBasicBlock::Ptr bb);
    void translate_call(std::shared_ptr<ir::Call> call, RVBasicBlock::Ptr bb);
    void translate_alloca(std::shared_ptr<ir::Alloca> alloca, RVBasicBlock::Ptr bb);
    void translate_gep(std::shared_ptr<ir::Getelementptr> gep, RVBasicBlock::Ptr bb);
    void translate_conversion(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb);
    void translate_memset(std::shared_ptr<ir::Memset> memset, RVBasicBlock::Ptr bb);

    // 辅助方法
    int calculate_array_size(std::shared_ptr<ir::ArrayType> arr_ty);
    bool pre_process(std::shared_ptr<ir::Instruction> instruction, bool predefine);
    void add_instruction(std::shared_ptr<RVInstruction> inst, RVBasicBlock::Ptr bb, bool predefine);

private:
    ir::Module *ir_module;
    RVModule::Ptr rv_module;
    RVFunction::Ptr current_function;
    RVBasicBlock::Ptr current_basic_block;

    // 映射表
    std::unordered_map<ir::Value *, std::shared_ptr<RVOperand>> value_to_operand;
    std::unordered_map<ir::BasicBlock *, std::string> bb_to_label;
    std::unordered_map<ir::Instruction *, std::vector<std::shared_ptr<RVInstruction>>> predefines;

    // 寄存器分配
    int next_temp_reg = 5;           // 从 t0(x5) 开始分配临时寄存器
    int next_temp_freg = 10;         // 从 fa0(f10) 开始分配临时浮点寄存器
    int next_virtual_int_reg = 0;    // 虚拟整数寄存器计数器
    int next_virtual_float_reg = 0;  // 虚拟浮点寄存器计数器
    int stack_offset = 0;            // 栈偏移
};

}  // namespace backend::riscv

#endif
