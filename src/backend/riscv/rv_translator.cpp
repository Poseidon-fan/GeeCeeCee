#include "rv_translator.hpp"

#include "../../ir/instruction.hpp"
#include "rv_instruction.hpp"
#include "rv_reg_info.hpp"

namespace backend::riscv {

RVModule::Ptr RVTranslator::translate(ir::Module *ir_module) {
    RVTranslator translator(ir_module);
    return translator.run();
}

RVModule::Ptr RVTranslator::run() {
    rv_module = std::make_shared<RVModule>();

    // 翻译所有全局变量
    for (const auto &ir_gv : ir_module->get_global_variables()) {
        // 判断是否为零初始化
        bool is_zero = false;
        if (auto ci = std::dynamic_pointer_cast<ir::ConstantInt>(ir_gv->get_init_value())) {
            is_zero = (ci->get_val() == 0);
        }
        if (is_zero) {
            rv_module->add_bss_variable(RVGlobalVar::create(ir_gv.get()));
        } else {
            rv_module->add_global_variable(RVGlobalVar::create(ir_gv.get()));
        }
    }

    // 翻译所有函数
    for (auto &ir_func : ir_module->get_functions()) {
        translate_function(ir_func);
    }

    return rv_module;
}

void RVTranslator::translate_function(std::shared_ptr<ir::Function> ir_func) {
    // 创建RISC-V函数
    current_function = rv_module->new_function(ir_func->get_name());

    // 生成基本块标签映射
    int block_index = 1;
    for (auto &ir_bb : ir_func->get_basic_blocks()) {
        std::string func_name = ir_func->get_name();
        if (!func_name.empty() && func_name[0] == '@') {
            func_name = func_name.substr(1);
        }
        bb_to_label[ir_bb.get()] = func_name + "_block" + std::to_string(block_index++);
    }

    // 处理函数参数
    auto entry_bb = current_function->new_block(get_label_name(ir_func->get_basic_blocks().front()));
    int int_arg_idx = 0;
    int float_arg_idx = 0;
    int stack_offset = 0;
    for (auto &arg : ir_func->get_arguments_ref()) {
        if (arg->get_type()->is_float_ty()) {
            if (float_arg_idx < 8) {
                auto freg = allocate_fregister();
                auto arg_reg = reg_info::get_float_arg_reg(float_arg_idx);
                entry_bb->add_inst(RVFmv_s::create(freg, arg_reg));
                value_to_operand[arg.get()] = freg;
                float_arg_idx++;
            } else {
                // 溢出参数从栈读取
                auto freg = allocate_fregister();
                entry_bb->add_inst(RVFlw::create(freg, RVImmediate::create(stack_offset), reg_info::get_sp()));
                value_to_operand[arg.get()] = freg;
                stack_offset += 4;
            }
        } else {
            if (int_arg_idx < 8) {
                auto reg = allocate_register();
                auto arg_reg = reg_info::get_arg_reg(int_arg_idx);
                entry_bb->add_inst(RVMv::create(reg, arg_reg));
                value_to_operand[arg.get()] = reg;
                int_arg_idx++;
            } else {
                // 溢出参数从栈读取
                auto reg = allocate_register();
                entry_bb->add_inst(RVLw::create(reg, RVImmediate::create(stack_offset), reg_info::get_sp()));
                value_to_operand[arg.get()] = reg;
                stack_offset += 4;
            }
        }
    }

    // 翻译所有基本块
    for (auto &ir_bb : ir_func->get_basic_blocks()) {
        // Entry block already created, instructions will be added to it.
        if (ir_bb != ir_func->get_basic_blocks().front()) {
            translate_basic_block(ir_bb, current_function);
        } else {
            auto rv_bb = current_function->get_blocks().front();
            for (auto &ir_inst : ir_bb->get_instructions()) {
                translate_instruction(ir_inst, rv_bb);
            }
        }
    }
}

void RVTranslator::translate_basic_block(std::shared_ptr<ir::BasicBlock> ir_bb, RVFunction::Ptr rv_func) {
    auto rv_bb = rv_func->new_block(get_label_name(ir_bb));

    // 翻译基本块中的所有指令
    for (auto &ir_inst : ir_bb->get_instructions()) {
        translate_instruction(ir_inst, rv_bb);
    }
}

void RVTranslator::translate_instruction(std::shared_ptr<ir::Instruction> ir_inst, RVBasicBlock::Ptr bb) {
    using InstrType = ir::Instruction::InstructionType;

    switch (ir_inst->get_ins_type()) {
        // 二元运算指令
        case InstrType::ADD:
        case InstrType::SUB:
        case InstrType::MUL:
        case InstrType::SDIV:
        case InstrType::SREM:
        case InstrType::AND:
        case InstrType::OR:
        case InstrType::XOR:
        case InstrType::SHL:
        case InstrType::LSHR:
        case InstrType::ASHR:
            translate_binary_op(ir_inst, bb);
            break;

        // 浮点运算指令
        case InstrType::FADD:
        case InstrType::FSUB:
        case InstrType::FMUL:
        case InstrType::FDIV:
            translate_binary_op(ir_inst, bb);
            break;

        // 内存操作指令
        case InstrType::LOAD:
            translate_load(std::dynamic_pointer_cast<ir::Load>(ir_inst), bb);
            break;
        case InstrType::STORE:
            translate_store(std::dynamic_pointer_cast<ir::Store>(ir_inst), bb);
            break;
        case InstrType::ALLOCA:
            translate_alloca(std::dynamic_pointer_cast<ir::Alloca>(ir_inst), bb);
            break;
        case InstrType::MEMSET:
            translate_memset(std::dynamic_pointer_cast<ir::Memset>(ir_inst), bb);
            break;

        // 比较指令
        case InstrType::ICMP:
            translate_icmp(std::dynamic_pointer_cast<ir::ICmp>(ir_inst), bb);
            break;
        case InstrType::FCMP:
            translate_fcmp(std::dynamic_pointer_cast<ir::FCmp>(ir_inst), bb);
            break;

        // 控制流指令
        case InstrType::BR:
            translate_br(std::dynamic_pointer_cast<ir::Br>(ir_inst), bb);
            break;
        case InstrType::RET:
            translate_ret(std::dynamic_pointer_cast<ir::Ret>(ir_inst), bb);
            break;
        case InstrType::CALL:
            translate_call(std::dynamic_pointer_cast<ir::Call>(ir_inst), bb);
            break;
        case InstrType::GETELEMENTPTR:
            translate_gep(std::dynamic_pointer_cast<ir::Getelementptr>(ir_inst), bb);
            break;
        case InstrType::TRUNC:
        case InstrType::ZEXT:
        case InstrType::BITCAST:
        case InstrType::FPTOSI:
        case InstrType::SITOFP:
            translate_conversion(ir_inst, bb);
            break;

        default:
            fprintf(stderr, "[RVTranslator] 未实现的指令类型: %d\n", static_cast<int>(ir_inst->get_ins_type()));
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
            if (inst->get_type()->is_integer_ty()) {
                bb->add_inst(RVDiv::create(result, operand1, operand2));
            } else {
                bb->add_inst(RVFdiv::create(result, operand1, operand2));
            }
            break;
        case InstrType::SREM:
            if (inst->get_type()->is_integer_ty()) {
                bb->add_inst(RVRem::create(result, operand1, operand2));
            } else {
                // 浮点模运算暂不支持，输出错误信息
                fprintf(stderr, "[RVTranslator] 浮点模运算暂不支持\n");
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
            bb->add_inst(RVLw::create(result, sp, offset));  // Fixed order: rd, rs1, offset
        } else if (load->get_type()->is_float_ty()) {
            bb->add_inst(RVFlw::create(result, sp, offset));
        }
    } else if (auto reg = std::dynamic_pointer_cast<RVRegister>(addr_op)) {
        // 指针寻址，支持GEP等
        auto zero_offset = RVImmediate::create(0);
        if (load->get_type()->is_integer_ty()) {
            bb->add_inst(RVLw::create(result, reg, zero_offset));  // Fixed order: rd, rs1, offset
        } else if (load->get_type()->is_float_ty()) {
            bb->add_inst(RVFlw::create(result, reg, zero_offset));
        }
    } else {
        // 其它情况
        auto zero_offset = RVImmediate::create(0);
        if (load->get_type()->is_integer_ty()) {
            bb->add_inst(RVLw::create(result, addr_op, zero_offset));  // Fixed order: rd, rs1, offset
        } else if (load->get_type()->is_float_ty()) {
            bb->add_inst(RVFlw::create(result, addr_op, zero_offset));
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
            bb->add_inst(RVSw::create(sp, value_op, offset));  // Fixed order: rs1, rs2, offset
        } else if (store->get_operands_ref().at(0)->get_type()->is_float_ty()) {
            bb->add_inst(RVFsw::create(sp, value_op, offset));
        } else {
            fprintf(stderr, "[RVTranslator] store类型暂不支持\n");
        }
    } else if (auto reg = std::dynamic_pointer_cast<RVRegister>(addr_op)) {
        auto zero_offset = RVImmediate::create(0);
        if (store->get_operands_ref().at(0)->get_type()->is_integer_ty()) {
            bb->add_inst(RVSw::create(reg, value_op, zero_offset));  // Fixed order: rs1, rs2, offset
        } else if (store->get_operands_ref().at(0)->get_type()->is_float_ty()) {
            bb->add_inst(RVFsw::create(reg, value_op, zero_offset));
        } else {
            fprintf(stderr, "[RVTranslator] store类型暂不支持\n");
        }
    } else {
        auto zero_offset = RVImmediate::create(0);
        if (store->get_operands_ref().at(0)->get_type()->is_integer_ty()) {
            bb->add_inst(RVSw::create(addr_op, value_op, zero_offset));  // Fixed order: rs1, rs2, offset
        } else if (store->get_operands_ref().at(0)->get_type()->is_float_ty()) {
            bb->add_inst(RVFsw::create(addr_op, value_op, zero_offset));
        } else {
            fprintf(stderr, "[RVTranslator] store类型暂不支持\n");
        }
    }
}

void RVTranslator::translate_ret(const std::shared_ptr<ir::Ret> &ret, RVBasicBlock::Ptr bb) {
    if (!ret->get_operands_ref().empty()) {
        auto return_val = get_operand(bb, ret->get_operands_ref().at(0));
        if (ret->get_operands_ref().at(0)->get_type()->is_float_ty()) {
            auto fa0 = reg_info::get_float_arg_reg(0);
            bb->add_inst(RVFmv_s::create(fa0, return_val));
        } else if (ret->get_operands_ref().at(0)->get_type()->is_integer_ty()) {
            auto a0 = reg_info::get_arg_reg(0);
            bb->add_inst(RVMv::create(a0, return_val));
        } else {
            fprintf(stderr, "[RVTranslator] ret类型暂不支持\n");
        }
    }

    // Epilogue
    int real_stack_size = (current_function->get_stack_size() + 15) / 16 * 16;
    if (real_stack_size > 0) {
        // restore return address
        bb->add_inst(RVLw::create(reg_info::get_ra(), reg_info::get_sp(), RVImmediate::create(real_stack_size - 4)));
        // restore stack pointer
        bb->add_inst(RVAddi::create(reg_info::get_sp(), reg_info::get_sp(), RVImmediate::create(real_stack_size)));
    }

    // 生成返回指令 (jr ra)
    bb->add_inst(RVJr::create(reg_info::get_ra()));
}

void RVTranslator::translate_br(const std::shared_ptr<ir::Br> &br, const RVBasicBlock::Ptr &bb) {
    if (br->is_cond_branch()) {
        // 条件跳转
        auto cond = get_operand(bb, br->get_operands_ref().at(0));
        auto true_label =
            RVLabel::create(get_label_name(std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref().at(1))));
        auto false_label =
            RVLabel::create(get_label_name(std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref().at(2))));

        auto zero = reg_info::get_zero();
        bb->add_inst(RVBne::create(cond, zero, true_label));
        bb->add_inst(RVJ::create(false_label));
    } else {
        // 无条件跳转
        auto target_label =
            RVLabel::create(get_label_name(std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref().at(0))));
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
        auto reg = allocate_register();
        auto imm = RVImmediate::create(constant->get_val());
        // 生成 li 指令加载常量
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

std::string RVTranslator::get_label_name(std::shared_ptr<ir::BasicBlock> bb) { return bb_to_label[bb.get()]; }

// TODO: 实现其他翻译方法
void RVTranslator::translate_icmp(std::shared_ptr<ir::ICmp> icmp, RVBasicBlock::Ptr bb) {
    // 实现整数比较
    auto lhs = get_operand(bb, icmp->get_operands_ref().at(0));
    auto rhs = get_operand(bb, icmp->get_operands_ref().at(1));
    auto result = allocate_register();
    value_to_operand[icmp.get()] = result;
    auto cmp_type = icmp->get_cmp_type();
    using CmpType = ir::ICmp::ICmpType;
    switch (cmp_type) {
        case CmpType::EQ: {
            auto tmp = allocate_register();
            bb->add_inst(RVSubw::create(tmp, lhs, rhs));
            // eq: (lhs == rhs) <=> (lhs - rhs == 0)
            bb->add_inst(RVSltiu::create(result, tmp, RVImmediate::create(1)));
            break;
        }
        case CmpType::NE: {
            auto tmp = allocate_register();
            bb->add_inst(RVSubw::create(tmp, rhs, lhs));
            // ne: (lhs != rhs) <=> (lhs - rhs != 0)
            bb->add_inst(RVSltu::create(result, RVImmediate::create(0), tmp));
            break;
        }
        case CmpType::SLT:
            bb->add_inst(RVSlt::create(result, lhs, rhs));
            break;
        case CmpType::SLE: {
            auto tmp = allocate_register();
            bb->add_inst(RVSlt::create(tmp, rhs, lhs));
            bb->add_inst(RVXori::create(result, tmp, RVImmediate::create(1)));
            break;
        }
        case CmpType::SGT:
            bb->add_inst(RVSlt::create(result, rhs, lhs));
            break;
        case CmpType::SGE: {
            auto tmp = allocate_register();
            bb->add_inst(RVSlt::create(tmp, lhs, rhs));
            bb->add_inst(RVXori::create(result, tmp, RVImmediate::create(1)));
            break;
        }
        default:
            fprintf(stderr, "[RVTranslator] 未实现的ICmp类型: %d\n", static_cast<int>(cmp_type));
            break;
    }
}

void RVTranslator::translate_fcmp(std::shared_ptr<ir::FCmp> fcmp, RVBasicBlock::Ptr bb) {
    // 实现浮点比较
    auto lhs = get_operand(bb, fcmp->get_operands_ref().at(0));
    auto rhs = get_operand(bb, fcmp->get_operands_ref().at(1));
    auto result = allocate_register();
    value_to_operand[fcmp.get()] = result;
    auto cmp_type = fcmp->get_cmp_type();
    using FCmpType = ir::FCmp::FCmpType;
    switch (cmp_type) {
        case FCmpType::OEQ:
            bb->add_inst(RVFeq::create(result, lhs, rhs));
            break;
        case FCmpType::ONE: {
            auto tmp = allocate_register();
            bb->add_inst(RVFeq::create(tmp, lhs, rhs));
            bb->add_inst(RVXori::create(result, tmp, RVImmediate::create(1)));
            break;
        }
        case FCmpType::OLT:
            bb->add_inst(RVFlt::create(result, lhs, rhs));
            break;
        case FCmpType::OLE: {
            auto tmp = allocate_register();
            bb->add_inst(RVFlt::create(tmp, rhs, lhs));
            bb->add_inst(RVXori::create(result, tmp, RVImmediate::create(1)));
            break;
        }
        case FCmpType::OGT:
            bb->add_inst(RVFlt::create(result, rhs, lhs));
            break;
        case FCmpType::OGE: {
            auto tmp = allocate_register();
            bb->add_inst(RVFlt::create(tmp, lhs, rhs));
            bb->add_inst(RVXori::create(result, tmp, RVImmediate::create(1)));
            break;
        }
        default:
            fprintf(stderr, "[RVTranslator] 未实现的FCmp类型: %d\n", static_cast<int>(cmp_type));
            break;
    }
}

void RVTranslator::translate_call(std::shared_ptr<ir::Call> call, RVBasicBlock::Ptr bb) {
    // 实现函数调用
    // 1. 参数传递
    int int_arg_idx = 0, float_arg_idx = 0, stack_arg_idx = 0;
    std::vector<std::shared_ptr<RVOperand>> stack_args;
    // call->get_operands_ref().at(0) 是callee
    for (size_t i = 1; i < call->get_operands_ref().size(); ++i) {
        auto &arg = call->get_operands_ref()[i];
        if (arg->get_type()->is_float_ty()) {
            if (float_arg_idx < 8) {
                auto freg = reg_info::get_float_arg_reg(float_arg_idx);
                auto src = get_operand(bb, arg);
                bb->add_inst(RVFmv_s::create(freg, src));
                float_arg_idx++;
            } else {
                stack_args.push_back(get_operand(bb, arg));
            }
        } else {
            if (int_arg_idx < 8) {
                auto reg = reg_info::get_arg_reg(int_arg_idx);
                auto src = get_operand(bb, arg);
                bb->add_inst(RVMv::create(reg, src));
                int_arg_idx++;
            } else {
                stack_args.push_back(get_operand(bb, arg));
            }
        }
    }
    // 2. 栈上传递超出参数
    int stack_offset = 0;
    for (auto &arg : stack_args) {
        bb->add_inst(RVSw::create(arg, RVImmediate::create(stack_offset), reg_info::get_sp()));
        stack_offset += 4;
    }
    // 3. 调用指令
    auto callee = std::dynamic_pointer_cast<ir::Function>(call->get_operands_ref().at(0));
    bb->add_inst(RVJal::create(reg_info::get_ra(), RVLabel::create(callee->get_name())));
    // 4. 返回值处理
    if (!call->get_type()->is_void_ty()) {
        if (call->get_type()->is_float_ty()) {
            auto res = allocate_fregister();
            bb->add_inst(RVFmv_s::create(res, reg_info::get_float_arg_reg(0)));
            value_to_operand[call.get()] = res;
        } else {
            auto res = allocate_register();
            bb->add_inst(RVMv::create(res, reg_info::get_arg_reg(0)));
            value_to_operand[call.get()] = res;
        }
    }
    // 其它类型参数暂不支持
    for (size_t i = 1; i < call->get_operands_ref().size(); ++i) {
        auto &arg = call->get_operands_ref()[i];
        if (!arg->get_type()->is_float_ty() && !arg->get_type()->is_integer_ty()) {
            fprintf(stderr, "[RVTranslator] call参数类型暂不支持\n");
        }
    }
}

void RVTranslator::translate_alloca(std::shared_ptr<ir::Alloca> alloca, RVBasicBlock::Ptr bb) {
    auto alloca_ty = alloca->get_type();
    int size = 0;
    // 支持数组类型分配
    if (alloca_ty->is_pointer_ty()) {
        auto ref_ty = std::dynamic_pointer_cast<ir::PointerType>(alloca_ty)->get_reference_type();
        if (ref_ty->is_array_ty()) {
            // 递归计算数组总大小
            auto arr_ty = std::dynamic_pointer_cast<ir::ArrayType>(ref_ty);
            size = arr_ty->get_size() * 4;  // 假设元素为4字节
        } else {
            size = 4;
        }
    } else if (alloca_ty->is_integer_ty() || alloca_ty->is_float_ty()) {
        size = 4;
    }
    int offset = current_function->alloc_stack(size);
    auto stk_operand = RVStk::create(offset);
    value_to_operand[alloca.get()] = stk_operand;
}

// GEP指令翻译：支持指针+多级偏移寻址
void RVTranslator::translate_gep(std::shared_ptr<ir::Getelementptr> gep, RVBasicBlock::Ptr bb) {
    // LLVM GEP: base + idx0 * scale0 + idx1 * scale1 + ...
    // base_ptr()指向数组变量
    auto base = get_operand(bb, gep->base_ptr());
    auto result = allocate_register();
    std::shared_ptr<RVOperand> addr = base;
    // get_indexes()第一个元素是0，后面才是各维下标
    const auto &indexes = gep->get_indexes();
    int n = indexes.size();
    if (n <= 1) {
        // 只有0，无偏移
        bb->add_inst(RVMv::create(result, addr));
        value_to_operand[gep.get()] = result;
        return;
    }
    // 获取数组类型信息
    auto type = gep->base_ptr()->get_type();
    // 如果是指针类型，取其指向的类型
    if (type->is_pointer_ty()) {
        type = std::dynamic_pointer_cast<ir::PointerType>(type)->get_reference_type();
    }
    // dims() 只能在ArrayType上调用
    std::vector<int> dim_sizes;
    if (type->is_array_ty()) {
        dim_sizes = std::dynamic_pointer_cast<ir::ArrayType>(type)->dims();
        // 递归到最底层元素类型
        while (type->is_array_ty()) {
            type = std::dynamic_pointer_cast<ir::ArrayType>(type)->get_element_type();
        }
    }
    // 元素类型的字节数
    int elem_bytes = type->bits_num() / 8;
    // 计算每一维的跨度
    std::vector<int> strides(dim_sizes.size(), 1);
    for (int i = dim_sizes.size() - 2; i >= 0; --i) {
        strides[i] = strides[i + 1] * dim_sizes[i + 1];
    }
    // 计算偏移
    auto offset = allocate_register();
    bb->add_inst(RVLi::create(offset, RVImmediate::create(0)));
    for (int i = 1; i < n; ++i) {
        auto idx = get_operand(bb, indexes[i]);
        int stride_val = 1;
        if ((i - 1) < (int)strides.size()) {
            stride_val = strides[i - 1];
        }
        auto tmp = allocate_register();
        if (stride_val != 1) {
            auto stride_imm = RVImmediate::create(stride_val);
            bb->add_inst(RVMul::create(tmp, idx, stride_imm));
        } else {
            tmp = idx;
        }
        auto sum = allocate_register();
        bb->add_inst(RVAdd::create(sum, offset, tmp));
        offset = sum;
    }
    // 乘以元素字节数
    if (elem_bytes != 1) {
        auto tmp_bytes = allocate_register();
        int shift = 0;
        int t = elem_bytes;
        while ((t & 1) == 0) { ++shift; t >>= 1; }
        if ((1 << shift) == elem_bytes) {
            bb->add_inst(RVSlli::create(tmp_bytes, offset, RVImmediate::create(shift)));
        } else {
            bb->add_inst(RVMul::create(tmp_bytes, offset, RVImmediate::create(elem_bytes)));
        }
        offset = tmp_bytes;
    }
    // addr + offset
    auto final_addr = allocate_register();
    bb->add_inst(RVAdd::create(final_addr, addr, offset));
    bb->add_inst(RVMv::create(result, final_addr));
    value_to_operand[gep.get()] = result;
}

void RVTranslator::translate_conversion(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    using InstrType = ir::Instruction::InstructionType;
    auto src = get_operand(bb, inst->get_operands_ref().at(0));
    auto result = allocate_register();
    value_to_operand[inst.get()] = result;
    switch (inst->get_ins_type()) {
        case InstrType::TRUNC:
        case InstrType::ZEXT:
        case InstrType::BITCAST:
            // 整型间转换直接赋值
            bb->add_inst(RVMv::create(result, src));
            break;
        case InstrType::FPTOSI:
            // 浮点转整型，使用fcvt.s.w等指令，简化处理
            bb->add_inst(RVFcvt_s_w::create(result, src));
            break;
        case InstrType::SITOFP:
            // 整型转浮点
            bb->add_inst(RVFcvt_s_w::create(result, src));
            break;
        default:
            fprintf(stderr, "[RVTranslator] 未实现的类型转换指令: %d\n", static_cast<int>(inst->get_ins_type()));
            break;
    }
}

void RVTranslator::translate_memset(std::shared_ptr<ir::Memset> memset, RVBasicBlock::Ptr bb) {
    // 只考虑局部变量（栈上分配）
    auto base = get_operand(bb, memset->get_operands_ref().at(0)); // 地址
    const int size = memset->get_size(); // 字节数
    const int val = memset->get_val();   // 只考虑val=0
    if (val != 0) {
        fprintf(stderr, "[RVTranslator] 只支持memset为0的情况\n");
        return;
    }
    // 生成循环，每4字节清零
    for (int offset = 0; offset < size; offset += 4) {
        auto off_imm = RVImmediate::create(offset);
        bb->add_inst(RVSw::create(base, reg_info::get_zero(), off_imm));
    }
}

}  // namespace backend::riscv
