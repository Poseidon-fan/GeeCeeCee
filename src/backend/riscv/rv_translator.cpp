#include "rv_translator.hpp"
#include "../../ir/instruction.hpp"
#include "rv_instruction.hpp"
#include "rv_reg_info.hpp"

namespace backend::riscv {

RVModule::Ptr RVTranslator::translate(ir::Module* ir_module) {
    RVTranslator translator(ir_module);
    return translator.run();
}

RVModule::Ptr RVTranslator::run() {
    rv_module = std::make_shared<RVModule>();
    
    // 翻译所有全局变量
    for (auto& ir_gv : ir_module->get_global_variables()) {
        rv_module->add_global_variable(RVGlobalVar::create(ir_gv.get()));
    }

    // 翻译所有函数
    for (auto& ir_func : ir_module->get_functions()) {
        translate_function(ir_func);
    }
    
    return rv_module;
}

void RVTranslator::translate_function(std::shared_ptr<ir::Function> ir_func) {
    // 创建RISC-V函数
    current_function = rv_module->new_function(ir_func->get_name());
    
    // 生成基本块标签映射
    for (auto& ir_bb : ir_func->get_basic_blocks()) {
        bb_to_label[ir_bb.get()] = ir_bb->get_name();
    }

    // 处理函数参数
    auto entry_bb = current_function->new_block(get_label_name(ir_func->get_basic_blocks().front()));
    int int_arg_idx = 0;
    int float_arg_idx = 0;
    for (auto& arg : ir_func->get_arguments_ref()) {
        if (arg->get_type()->is_float_ty()) {
            if (float_arg_idx < 8) {
                auto freg = allocate_fregister();
                auto arg_reg = reg_info::get_float_arg_reg(float_arg_idx);
                entry_bb->add_inst(RVFmv_s::create(freg, arg_reg));
                value_to_operand[arg.get()] = freg;
                float_arg_idx++;
            } else {
                // TODO: load argument from stack
            }
        } else {
            if (int_arg_idx < 8) {
                auto reg = allocate_register();
                auto arg_reg = reg_info::get_arg_reg(int_arg_idx);
                entry_bb->add_inst(RVMv::create(reg, arg_reg));
                value_to_operand[arg.get()] = reg;
            } else {
                // TODO: load argument from stack
            }
            int_arg_idx++;
        }
    }
    
    // 翻译所有基本块
    for (auto& ir_bb : ir_func->get_basic_blocks()) {
        // Entry block already created, instructions will be added to it.
        if (ir_bb != ir_func->get_basic_blocks().front()) {
            translate_basic_block(ir_bb, current_function);
        } else {
            auto rv_bb = current_function->get_blocks().front();
            for (auto& ir_inst : ir_bb->get_instructions()) {
                translate_instruction(ir_inst, rv_bb);
            }
        }
    }
}

void RVTranslator::translate_basic_block(std::shared_ptr<ir::BasicBlock> ir_bb, RVFunction::Ptr rv_func) {
    auto rv_bb = rv_func->new_block(get_label_name(ir_bb));
    
    // 翻译基本块中的所有指令
    for (auto& ir_inst : ir_bb->get_instructions()) {
        translate_instruction(ir_inst, rv_bb);
    }
}

void RVTranslator::translate_instruction(std::shared_ptr<ir::Instruction> ir_inst, RVBasicBlock::Ptr rv_bb) {
    using InstrType = ir::Instruction::InstructionType;
    
    switch (ir_inst->get_ins_type()) {
        // 二元运算指令
        case InstrType::ADD:
        case InstrType::SUB:
        case InstrType::MUL:
        case InstrType::SDIV:
        case InstrType::UDIV:
        case InstrType::SREM:
        case InstrType::UREM:
        case InstrType::AND:
        case InstrType::OR:
        case InstrType::XOR:
        case InstrType::SHL:
        case InstrType::LSHR:
        case InstrType::ASHR:
            translate_binary_op(ir_inst, rv_bb);
            break;
            
        // 浮点运算指令
        case InstrType::FADD:
        case InstrType::FSUB:
        case InstrType::FMUL:
        case InstrType::FDIV:
            translate_binary_op(ir_inst, rv_bb);
            break;
            
        // 内存操作指令
        case InstrType::LOAD:
            translate_load(std::dynamic_pointer_cast<ir::Load>(ir_inst), rv_bb);
            break;
        case InstrType::STORE:
            translate_store(std::dynamic_pointer_cast<ir::Store>(ir_inst), rv_bb);
            break;
        case InstrType::ALLOCA:
            translate_alloca(std::dynamic_pointer_cast<ir::Alloca>(ir_inst), rv_bb);
            break;
            
        // 比较指令
        case InstrType::ICMP:
            translate_icmp(std::dynamic_pointer_cast<ir::ICmp>(ir_inst), rv_bb);
            break;
        case InstrType::FCMP:
            translate_fcmp(std::dynamic_pointer_cast<ir::FCmp>(ir_inst), rv_bb);
            break;
            
        // 控制流指令
        case InstrType::BR:
            translate_br(std::dynamic_pointer_cast<ir::Br>(ir_inst), rv_bb);
            break;
        case InstrType::RET:
            translate_ret(std::dynamic_pointer_cast<ir::Ret>(ir_inst), rv_bb);
            break;
        case InstrType::CALL:
            translate_call(std::dynamic_pointer_cast<ir::Call>(ir_inst), rv_bb);
            break;
            
        default:
            // TODO: 实现其他指令类型
            break;
    }
}

void RVTranslator::translate_binary_op(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    auto operand1 = get_operand(bb, inst->get_operands_ref().at(0));
    auto operand2 = get_operand(bb, inst->get_operands_ref().at(1));
    auto result = allocate_register();
    
    // 将结果寄存器与IR值关联
    value_to_operand[inst.get()] = result;
    
    using InstrType = ir::Instruction::InstructionType;
    switch (inst->get_ins_type()) {
                 case InstrType::ADD:
             if (inst->get_type()->is_integer_ty()) {
                 bb->add_inst(RVAdd::create(result, operand1, operand2));
             } else {
                 bb->add_inst(RVFadd::create(result, operand1, operand2));
             }
             break;
         case InstrType::SUB:
             if (inst->get_type()->is_integer_ty()) {
                 bb->add_inst(RVSub::create(result, operand1, operand2));
             } else {
                 bb->add_inst(RVFsub::create(result, operand1, operand2));
             }
             break;
         case InstrType::MUL:
             if (inst->get_type()->is_integer_ty()) {
                 bb->add_inst(RVMul::create(result, operand1, operand2));
             } else {
                 bb->add_inst(RVFmul::create(result, operand1, operand2));
             }
             break;
         case InstrType::SDIV:
         case InstrType::UDIV:
             if (inst->get_type()->is_integer_ty()) {
                 bb->add_inst(RVDiv::create(result, operand1, operand2));
             } else {
                 bb->add_inst(RVFdiv::create(result, operand1, operand2));
             }
             break;
         case InstrType::AND:
             bb->add_inst(RVAnd::create(result, operand1, operand2));
             break;
         case InstrType::OR:
             bb->add_inst(RVOr::create(result, operand1, operand2));
             break;
         case InstrType::XOR:
             bb->add_inst(RVXor::create(result, operand1, operand2));
             break;
         case InstrType::SHL:
             bb->add_inst(RVSll::create(result, operand1, operand2));
             break;
         case InstrType::LSHR:
             bb->add_inst(RVSrl::create(result, operand1, operand2));
             break;
         case InstrType::ASHR:
             bb->add_inst(RVSra::create(result, operand1, operand2));
             break;
        default:
            break;
    }
}

void RVTranslator::translate_load(std::shared_ptr<ir::Load> load, RVBasicBlock::Ptr bb) {
    auto addr_op = get_operand(bb, load->get_operands_ref().at(0));
    auto result = allocate_register();
    value_to_operand[load.get()] = result;
    
    if (auto stk_op = std::dynamic_pointer_cast<RVStk>(addr_op)) {
        auto sp = reg_info::get_sp();
        auto offset = RVImmediate::create(stk_op->get_offset());
        if (load->get_type()->is_integer_ty()) {
            bb->add_inst(RVLw::create(result, offset, sp));
        } else if (load->get_type()->is_float_ty()) {
            bb->add_inst(RVFlw::create(result, offset, sp));
        }
    } else {
        // Fallback for non-stack address (e.g., global or pointer)
        auto zero_offset = RVImmediate::create(0);
        if (load->get_type()->is_integer_ty()) {
            bb->add_inst(RVLw::create(result, zero_offset, addr_op));
        } else if (load->get_type()->is_float_ty()) {
            bb->add_inst(RVFlw::create(result, zero_offset, addr_op));
        }
    }
}

void RVTranslator::translate_store(std::shared_ptr<ir::Store> store, RVBasicBlock::Ptr bb) {
    auto value_op = get_operand(bb, store->get_operands_ref().at(0));
    auto addr_op = get_operand(bb, store->get_operands_ref().at(1));

    if (auto stk_op = std::dynamic_pointer_cast<RVStk>(addr_op)) {
        auto sp = reg_info::get_sp();
        auto offset = RVImmediate::create(stk_op->get_offset());
        if (store->get_operands_ref().at(0)->get_type()->is_integer_ty()) {
            bb->add_inst(RVSw::create(value_op, offset, sp));
        } else if (store->get_operands_ref().at(0)->get_type()->is_float_ty()) {
            bb->add_inst(RVFsw::create(value_op, offset, sp));
        }
    } else {
        // Fallback for non-stack address
        auto zero_offset = RVImmediate::create(0);
        if (store->get_operands_ref().at(0)->get_type()->is_integer_ty()) {
            bb->add_inst(RVSw::create(value_op, zero_offset, addr_op));
        } else if (store->get_operands_ref().at(0)->get_type()->is_float_ty()) {
            bb->add_inst(RVFsw::create(value_op, zero_offset, addr_op));
        }
    }
}

void RVTranslator::translate_ret(const std::shared_ptr<ir::Ret> &ret, RVBasicBlock::Ptr bb) {
    if (!ret->get_operands_ref().empty()) {
        // 返回值
        auto return_val = get_operand(bb, ret->get_operands_ref().at(0));
        if (ret->get_operands_ref().at(0)->get_type()->is_float_ty()) {
            auto fa0 = reg_info::get_float_arg_reg(0);
            bb->add_inst(RVFmv_s::create(fa0, return_val));
        } else {
            auto a0 = reg_info::get_arg_reg(0);
            bb->add_inst(RVMv::create(a0, return_val));
        }
    }
     
    // Epilogue
    int real_stack_size = (current_function->get_stack_size() + 15) / 16 * 16;
    if (real_stack_size > 0) {
        // restore return address
        bb->add_inst(RVLw::create(reg_info::get_ra(), RVImmediate::create(real_stack_size - 4), reg_info::get_sp()));
        // restore stack pointer
        bb->add_inst(RVAddi::create(reg_info::get_sp(), reg_info::get_sp(), RVImmediate::create(real_stack_size)));
    }

    // 生成返回指令 (ret)
    bb->add_inst(RVRet::create());
}

void RVTranslator::translate_br(const std::shared_ptr<ir::Br> &br, const RVBasicBlock::Ptr &bb) {
    if (br->is_cond_branch()) {
        // 条件跳转
        auto cond = get_operand(bb, br->get_operands_ref().at(0));
        auto true_label = RVLabel::create(get_label_name(
            std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref().at(1))));
        auto false_label = RVLabel::create(get_label_name(
            std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref().at(2))));
        
        auto zero = reg_info::get_zero();
        bb->add_inst(RVBne::create(cond, zero, true_label));
        bb->add_inst(RVJ::create(false_label));
     } else {
         // 无条件跳转
         auto target_label = RVLabel::create(get_label_name(
             std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref().at(0))));
         bb->add_inst(RVJ::create(target_label));
    }
}

std::shared_ptr<RVOperand> RVTranslator::get_operand(RVBasicBlock::Ptr bb, std::shared_ptr<ir::Value> ir_value) {
    // 如果已经有映射，直接返回
    if (value_to_operand.find(ir_value.get()) != value_to_operand.end()) {
        return value_to_operand[ir_value.get()];
    }
    
    // 检查是否是常量
    if (auto constant = std::dynamic_pointer_cast<ir::ConstantInt>(ir_value)) {
        auto imm = RVImmediate::create(constant->get_val());
        // li 伪指令需要一个临时寄存器
        auto reg = allocate_register();
        bb->add_inst(RVLi::create(reg, imm));
        value_to_operand[ir_value.get()] = reg;
        return reg;
    }
    
    if (auto constant = std::dynamic_pointer_cast<ir::ConstantFloat>(ir_value)) {
        auto f_const = rv_module->get_or_create_float_const(constant->get_val());
        auto label_name = f_const->getName();

        auto addr_reg = std::dynamic_pointer_cast<RVRegister>(allocate_register());
        auto f_dest_reg = allocate_fregister();
        
        auto label = RVLabel::create(label_name);
        bb->add_inst(RVLui::create(addr_reg, RVHi::create(label)));
        bb->add_inst(RVFlw::create(f_dest_reg, RVLo::create(label), addr_reg));

        value_to_operand[ir_value.get()] = f_dest_reg;
        return f_dest_reg;
    }
    
    // 如果是全局变量
    if (auto gv = std::dynamic_pointer_cast<ir::GlobalVariable>(ir_value)) {
        auto addr_reg = allocate_register();
        auto label_name = gv->get_name();

        auto label = RVLabel::create(label_name);
        bb->add_inst(RVLui::create(addr_reg, RVHi::create(label)));
        bb->add_inst(RVAddi::create(addr_reg, addr_reg, RVLo::create(label)));
        
        value_to_operand[ir_value.get()] = addr_reg;
        return addr_reg;
    }

    // 默认分配一个新寄存器
    auto reg = allocate_register();
    value_to_operand[ir_value.get()] = reg;
    return reg;
}

std::shared_ptr<RVOperand> RVTranslator::allocate_register() {
    // Use virtual registers instead of physical registers
    return allocate_virtual_register(RVVirtualRegister::RegType::INT_TYPE);
}

std::shared_ptr<RVRegister> RVTranslator::allocate_fregister() {
    // Use virtual registers for float registers too
    auto vir_reg = allocate_virtual_register(RVVirtualRegister::RegType::FLOAT_TYPE);
    // For now, we still need to return RVRegister for compatibility
    // This is a temporary solution until we fully migrate to virtual registers
    auto reg_id = next_temp_freg++;
    return RVRegister::create(reg_id, "f" + std::to_string(reg_id));
}

std::shared_ptr<RVVirtualRegister> RVTranslator::allocate_virtual_register(RVVirtualRegister::RegType reg_type) {
    int index;
    if (reg_type == RVVirtualRegister::RegType::INT_TYPE) {
        index = next_virtual_int_reg++;
    } else {
        index = next_virtual_float_reg++;
    }
    
    return RVVirtualRegister::create(index, reg_type, current_function);
}

std::string RVTranslator::get_label_name(std::shared_ptr<ir::BasicBlock> bb) {
    return bb_to_label[bb.get()];
}

// TODO: 实现其他翻译方法
void RVTranslator::translate_icmp(std::shared_ptr<ir::ICmp> icmp, RVBasicBlock::Ptr bb) {
    // 实现整数比较
}

void RVTranslator::translate_fcmp(std::shared_ptr<ir::FCmp> fcmp, RVBasicBlock::Ptr bb) {
    // 实现浮点比较
}

void RVTranslator::translate_call(std::shared_ptr<ir::Call> call, RVBasicBlock::Ptr bb) {
    // 实现函数调用
}

void RVTranslator::translate_alloca(std::shared_ptr<ir::Alloca> alloca, RVBasicBlock::Ptr bb) {
    auto alloca_ty = alloca->get_type();
    int size = 0;
    if (alloca_ty->is_integer_ty() || alloca_ty->is_float_ty() || alloca_ty->is_pointer_ty()) {
        size = 4; // Assuming 32-bit architecture
    }
    // TODO: Handle array allocations
    
    int offset = current_function->alloc_stack(size);
    auto stk_operand = RVStk::create(offset);
    value_to_operand[alloca.get()] = stk_operand;
}

} // namespace backend::riscv 