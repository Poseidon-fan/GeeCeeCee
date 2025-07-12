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

    // 递归收集全局变量中的所有浮点常量
    auto collect_global_float_constants = [this](const std::shared_ptr<ir::Constant> &cst, auto &&self_ref) -> void {
        if (!cst) return;
        if (auto f = std::dynamic_pointer_cast<ir::ConstantFloat>(cst)) {
            rv_module->get_or_create_float_const(f->get_val());
        } else if (auto arr = std::dynamic_pointer_cast<ir::ConstantArray>(cst)) {
            for (const auto &elem : arr->get_vals()) {
                self_ref(std::dynamic_pointer_cast<ir::Constant>(elem), self_ref);
            }
        }
        // 可扩展：结构体等类型
    };

    // 翻译所有全局变量
    for (const auto &ir_gv : ir_module->get_global_variables()) {
        // 收集全局变量中的浮点常量
        auto init = ir_gv->get_init_value();
        if (init) {
            collect_global_float_constants(std::dynamic_pointer_cast<ir::Constant>(init), collect_global_float_constants);
        }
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
    // 检查操作数数量
    auto &operands = inst->get_operands_ref();
    if (operands.size() < 2) {
        fprintf(stderr, "[RVTranslator] 错误：二元操作指令操作数不足\n");
        return;
    }
    
    // 检查操作数是否为空
    if (!operands[0] || !operands[1]) {
        fprintf(stderr, "[RVTranslator] 错误：二元操作指令操作数为空\n");
        return;
    }
    
    auto operand1 = get_operand(bb, operands[0]);
    auto operand2 = get_operand(bb, operands[1]);
    auto result = allocate_register();
    value_to_operand[inst.get()] = result;

    auto ins_type = inst->get_ins_type();
    switch (ins_type) {
        case ir::Instruction::InstructionType::ADD:
            bb->add_inst(RVAddw::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::SUB:
            bb->add_inst(RVSubw::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::MUL:
            bb->add_inst(RVMulw::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::SDIV:
            bb->add_inst(RVDivw::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::SREM:
            bb->add_inst(RVRemw::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::FADD:
            bb->add_inst(RVFadd::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::FSUB:
            bb->add_inst(RVFsub::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::FMUL:
            bb->add_inst(RVFmul::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::FDIV:
            bb->add_inst(RVFdiv::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::FREM:
            // 浮点模运算暂不支持
            fprintf(stderr, "[RVTranslator] 浮点模运算暂不支持\n");
            break;
        case ir::Instruction::InstructionType::SHL:
            bb->add_inst(RVSllw::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::LSHR:
            bb->add_inst(RVSrlw::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::ASHR:
            bb->add_inst(RVSraw::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::AND:
            bb->add_inst(RVAnd::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::OR:
            bb->add_inst(RVOr::create(result, operand1, operand2));
            break;
        case ir::Instruction::InstructionType::XOR:
            bb->add_inst(RVXor::create(result, operand1, operand2));
            break;
        default:
            fprintf(stderr, "[RVTranslator] 未实现的二元操作类型: %d\n", static_cast<int>(ins_type));
            break;
    }
}

void RVTranslator::translate_load(std::shared_ptr<ir::Load> load, RVBasicBlock::Ptr bb) {
    // 检查操作数数量
    auto &operands = load->get_operands_ref();
    if (operands.size() < 1) {
        fprintf(stderr, "[RVTranslator] 错误：Load指令操作数不足\n");
        return;
    }
    
    // 检查操作数是否为空
    if (!operands[0]) {
        fprintf(stderr, "[RVTranslator] 错误：Load指令操作数为空\n");
        return;
    }
    
    auto addr_op = get_operand(bb, operands[0]);
    auto result = allocate_register();
    value_to_operand[load.get()] = result;

    if (load->get_type()->is_integer_ty()) {
        bb->add_inst(RVLw::create(result, RVImmediate::create(0), addr_op));
    } else if (load->get_type()->is_float_ty()) {
        auto f_result = allocate_fregister();
        value_to_operand[load.get()] = f_result;
        bb->add_inst(RVFlw::create(f_result, RVImmediate::create(0), addr_op));
    } else {
        fprintf(stderr, "[RVTranslator] 未实现的Load类型\n");
    }
}

void RVTranslator::translate_store(std::shared_ptr<ir::Store> store, RVBasicBlock::Ptr bb) {
    // 检查操作数数量
    auto &operands = store->get_operands_ref();
    if (operands.size() < 2) {
        fprintf(stderr, "[RVTranslator] 错误：Store指令操作数不足\n");
        return;
    }
    
    // 检查操作数是否为空
    if (!operands[0] || !operands[1]) {
        fprintf(stderr, "[RVTranslator] 错误：Store指令操作数为空\n");
        return;
    }
    
    auto value_op = get_operand(bb, operands[0]);
    auto addr_op = get_operand(bb, operands[1]);

    if (store->get_operands_ref().at(0)->get_type()->is_integer_ty()) {
        bb->add_inst(RVSw::create(value_op, RVImmediate::create(0), addr_op));
    } else if (store->get_operands_ref().at(0)->get_type()->is_float_ty()) {
        bb->add_inst(RVFsw::create(value_op, RVImmediate::create(0), addr_op));
    } else {
        fprintf(stderr, "[RVTranslator] 未实现的Store类型\n");
    }
}

void RVTranslator::translate_ret(const std::shared_ptr<ir::Ret> &ret, RVBasicBlock::Ptr bb) {
    if (!ret->get_operands_ref().empty()) {
        // 检查操作数是否为空
        if (!ret->get_operands_ref().at(0)) {
            fprintf(stderr, "[RVTranslator] 错误：Ret指令操作数为空\n");
            return;
        }
        
        auto return_val = get_operand(bb, ret->get_operands_ref().at(0));
        if (ret->get_operands_ref().at(0)->get_type()->is_float_ty()) {
            bb->add_inst(RVFmv_s::create(reg_info::get_float_arg_reg(0), return_val));
        } else if (ret->get_operands_ref().at(0)->get_type()->is_integer_ty()) {
            bb->add_inst(RVMv::create(reg_info::get_arg_reg(0), return_val));
        } else {
            fprintf(stderr, "[RVTranslator] 未实现的返回类型\n");
        }
    }
    bb->add_inst(RVRet::create());
}

void RVTranslator::translate_br(const std::shared_ptr<ir::Br> &br, const RVBasicBlock::Ptr &bb) {
    auto &operands = br->get_operands_ref();
    
    if (br->is_cond_branch()) {
        // 条件跳转
        if (operands.size() < 3) {
            fprintf(stderr, "[RVTranslator] 错误：条件跳转指令操作数不足\n");
            return;
        }
        
        // 检查操作数是否为空
        if (!operands[0] || !operands[1] || !operands[2]) {
            fprintf(stderr, "[RVTranslator] 错误：条件跳转指令操作数为空\n");
            return;
        }
        
        auto cond = get_operand(bb, operands[0]);
        auto true_block = std::dynamic_pointer_cast<ir::BasicBlock>(operands[1]);
        auto false_block = std::dynamic_pointer_cast<ir::BasicBlock>(operands[2]);
        
        if (!true_block || !false_block) {
            fprintf(stderr, "[RVTranslator] 错误：条件跳转指令的目标基本块为空\n");
            return;
        }
        
        auto true_label = RVLabel::create(get_label_name(true_block));
        auto false_label = RVLabel::create(get_label_name(false_block));

        auto zero = reg_info::get_zero();
        bb->add_inst(RVBne::create(cond, zero, true_label));
        bb->add_inst(RVJ::create(false_label));
    } else {
        // 无条件跳转
        if (operands.size() < 1) {
            fprintf(stderr, "[RVTranslator] 错误：无条件跳转指令操作数不足\n");
            return;
        }
        
        if (!operands[0]) {
            fprintf(stderr, "[RVTranslator] 错误：无条件跳转指令操作数为空\n");
            return;
        }
        
        auto target_block = std::dynamic_pointer_cast<ir::BasicBlock>(operands[0]);
        if (!target_block) {
            fprintf(stderr, "[RVTranslator] 错误：无条件跳转指令的目标基本块为空\n");
            return;
        }
        
        auto target_label = RVLabel::create(get_label_name(target_block));
        bb->add_inst(RVJ::create(target_label));
    }
}

std::shared_ptr<RVOperand> RVTranslator::get_operand(RVBasicBlock::Ptr bb, std::shared_ptr<ir::Value> ir_value) {
    // 空指针检查
    if (!ir_value) {
        fprintf(stderr, "[RVTranslator] 错误：尝试获取空指针操作数\n");
        // 返回一个默认寄存器以避免崩溃
        auto reg = allocate_register();
        return reg;
    }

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
        bb->add_inst(RVLui::create(addr_reg, label));
        bb->add_inst(RVFlw::create(f_dest_reg, label, addr_reg));

        value_to_operand[ir_value.get()] = f_dest_reg;
        return f_dest_reg;
    }

    // 如果是全局变量
    if (auto gv = std::dynamic_pointer_cast<ir::GlobalVariable>(ir_value)) {
        auto addr_reg = allocate_register();
        auto label_name = gv->get_name();

        auto label = RVLabel::create(label_name);
        bb->add_inst(RVLui::create(addr_reg, label));
        bb->add_inst(RVAddi::create(addr_reg, addr_reg, label));

        value_to_operand[ir_value.get()] = addr_reg;
        return addr_reg;
    }

    // 如果是参数
    if (auto arg = std::dynamic_pointer_cast<ir::Argument>(ir_value)) {
        // 参数已经在函数开始时处理，这里应该已经有映射
        fprintf(stderr, "[RVTranslator] 警告：未找到参数的映射，分配新寄存器\n");
        if (arg->get_type()->is_float_ty()) {
            auto reg = allocate_fregister();
            value_to_operand[ir_value.get()] = reg;
            return reg;
        } else {
            auto reg = allocate_register();
            value_to_operand[ir_value.get()] = reg;
            return reg;
        }
    }

    // 如果是指令
    if (auto inst = std::dynamic_pointer_cast<ir::Instruction>(ir_value)) {
        // 指令应该已经被翻译过，这里应该已经有映射
        fprintf(stderr, "[RVTranslator] 警告：未找到指令的映射，分配新寄存器\n");
        if (inst->get_type()->is_float_ty()) {
            auto reg = allocate_fregister();
            value_to_operand[ir_value.get()] = reg;
            return reg;
        } else {
            auto reg = allocate_register();
            value_to_operand[ir_value.get()] = reg;
            return reg;
        }
    }

    // 默认分配一个新寄存器
    fprintf(stderr, "[RVTranslator] 警告：未知类型的操作数，分配新寄存器\n");
    auto reg = allocate_register();
    value_to_operand[ir_value.get()] = reg;
    return reg;
}

std::shared_ptr<RVOperand> RVTranslator::allocate_register() {
    // Use virtual registers instead of physical registers
    return allocate_virtual_register(RVVirtualRegister::RegType::INT_TYPE);
}

// 修改 allocate_fregister 只分配虚拟浮点寄存器
std::shared_ptr<RVOperand> RVTranslator::allocate_fregister() {
    return allocate_virtual_register(RVVirtualRegister::RegType::FLOAT_TYPE);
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
    // 检查操作数数量
    auto &operands = icmp->get_operands_ref();
    if (operands.size() < 2) {
        fprintf(stderr, "[RVTranslator] 错误：ICmp指令操作数不足\n");
        return;
    }
    
    // 检查操作数是否为空
    if (!operands[0] || !operands[1]) {
        fprintf(stderr, "[RVTranslator] 错误：ICmp指令操作数为空\n");
        return;
    }
    
    auto lhs = get_operand(bb, operands[0]);
    auto rhs = get_operand(bb, operands[1]);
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
    // 检查操作数数量
    auto &operands = fcmp->get_operands_ref();
    if (operands.size() < 2) {
        fprintf(stderr, "[RVTranslator] 错误：FCmp指令操作数不足\n");
        return;
    }
    
    // 检查操作数是否为空
    if (!operands[0] || !operands[1]) {
        fprintf(stderr, "[RVTranslator] 错误：FCmp指令操作数为空\n");
        return;
    }
    
    auto lhs = get_operand(bb, operands[0]);
    auto rhs = get_operand(bb, operands[1]);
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
        case FCmpType::OLE:
            bb->add_inst(RVFle::create(result, lhs, rhs));
            break;
        case FCmpType::OGT:
            bb->add_inst(RVFlt::create(result, rhs, lhs));
            break;
        case FCmpType::OGE:
            bb->add_inst(RVFle::create(result, rhs, lhs));
            break;
        case FCmpType::UEQ:
            // UEQ = !(UNE)
            {
                auto tmp = allocate_register();
                bb->add_inst(RVFeq::create(tmp, lhs, rhs));
                bb->add_inst(RVXori::create(result, tmp, RVImmediate::create(1)));
            }
            break;
        case FCmpType::UNE:
            bb->add_inst(RVFeq::create(result, lhs, rhs));
            break;
        case FCmpType::ULT:
            bb->add_inst(RVFlt::create(result, lhs, rhs));
            break;
        case FCmpType::ULE:
            bb->add_inst(RVFle::create(result, lhs, rhs));
            break;
        case FCmpType::UGT:
            bb->add_inst(RVFlt::create(result, rhs, lhs));
            break;
        case FCmpType::UGE:
            bb->add_inst(RVFle::create(result, rhs, lhs));
            break;
        case FCmpType::ORD:
            // ORD = !(UNO)
            {
                auto tmp = allocate_register();
                bb->add_inst(RVFeq::create(tmp, lhs, lhs)); // 检查lhs是否为NaN
                auto tmp2 = allocate_register();
                bb->add_inst(RVFeq::create(tmp2, rhs, rhs)); // 检查rhs是否为NaN
                bb->add_inst(RVAnd::create(result, tmp, tmp2));
            }
            break;
        case FCmpType::UNO:
            // UNO = isNaN(lhs) || isNaN(rhs)
            {
                auto tmp = allocate_register();
                bb->add_inst(RVFeq::create(tmp, lhs, lhs)); // 检查lhs是否为NaN
                auto tmp2 = allocate_register();
                bb->add_inst(RVFeq::create(tmp2, rhs, rhs)); // 检查rhs是否为NaN
                bb->add_inst(RVXori::create(tmp, tmp, RVImmediate::create(1)));
                bb->add_inst(RVXori::create(tmp2, tmp2, RVImmediate::create(1)));
                bb->add_inst(RVOr::create(result, tmp, tmp2));
            }
            break;
        default:
            fprintf(stderr, "[RVTranslator] 未实现的FCmp类型: %d\n", static_cast<int>(cmp_type));
            break;
    }
}

void RVTranslator::translate_call(std::shared_ptr<ir::Call> call, RVBasicBlock::Ptr bb) {
    // 实现函数调用
    // 检查操作数数量
    auto &operands = call->get_operands_ref();
    if (operands.size() < 1) {
        fprintf(stderr, "[RVTranslator] 错误：Call指令操作数不足\n");
        return;
    }
    
    // 检查操作数是否为空
    if (!operands[0]) {
        fprintf(stderr, "[RVTranslator] 错误：Call指令操作数为空\n");
        return;
    }
    
    // 1. 参数传递
    int int_arg_idx = 0, float_arg_idx = 0, stack_arg_idx = 0;
    std::vector<std::shared_ptr<RVOperand>> stack_args;
    // call->get_operands_ref().at(0) 是callee
    for (size_t i = 1; i < call->get_operands_ref().size(); ++i) {
        auto &arg = call->get_operands_ref()[i];
        if (!arg) {
            fprintf(stderr, "[RVTranslator] 警告：Call指令参数为空，跳过\n");
            continue;
        }
        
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
    // 3. 调用函数
    auto callee = std::dynamic_pointer_cast<ir::Function>(call->get_operands_ref().at(0));
    if (!callee) {
        fprintf(stderr, "[RVTranslator] 错误：Call指令的callee不是函数\n");
        return;
    }
    bb->add_inst(RVJal::create(reg_info::get_ra(), RVLabel::create(callee->get_name())));
    // 4. 处理返回值
    if (call->get_type()->is_integer_ty()) {
        auto result = allocate_register();
        value_to_operand[call.get()] = result;
        bb->add_inst(RVMv::create(result, reg_info::get_arg_reg(0)));
    } else if (call->get_type()->is_float_ty()) {
        auto result = allocate_fregister();
        value_to_operand[call.get()] = result;
        bb->add_inst(RVFmv_s::create(result, reg_info::get_float_arg_reg(0)));
    }
    // 5. 恢复栈指针
    if (stack_offset > 0) {
        bb->add_inst(RVAddi::create(reg_info::get_sp(), reg_info::get_sp(), RVImmediate::create(stack_offset)));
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
    // 检查操作数数量
    auto &operands = gep->get_operands_ref();
    if (operands.size() < 1) {
        fprintf(stderr, "[RVTranslator] 错误：GEP指令操作数不足\n");
        return;
    }
    
    // 检查操作数是否为空
    if (!operands[0]) {
        fprintf(stderr, "[RVTranslator] 错误：GEP指令操作数为空\n");
        return;
    }
    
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
        // 检查索引是否为空
        if (i >= indexes.size() || !indexes[i]) {
            fprintf(stderr, "[RVTranslator] 错误：GEP指令索引为空\n");
            return;
        }
        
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
    // 检查操作数数量
    auto &operands = inst->get_operands_ref();
    if (operands.size() < 1) {
        fprintf(stderr, "[RVTranslator] 错误：类型转换指令操作数不足\n");
        return;
    }
    
    // 检查操作数是否为空
    if (!operands[0]) {
        fprintf(stderr, "[RVTranslator] 错误：类型转换指令操作数为空\n");
        return;
    }
    
    using InstrType = ir::Instruction::InstructionType;
    auto src = get_operand(bb, operands[0]);
    
    switch (inst->get_ins_type()) {
        case InstrType::TRUNC:
        case InstrType::ZEXT:
        case InstrType::BITCAST:
            // 整型间转换直接赋值
            {
                auto result = allocate_register();
                value_to_operand[inst.get()] = result;
                bb->add_inst(RVMv::create(result, src));
            }
            break;
        case InstrType::FPTOSI:
            // 浮点转整型
            {
                auto result = allocate_register();
                value_to_operand[inst.get()] = result;
                bb->add_inst(RVFcvt_w_s::create(result, src));
            }
            break;
        case InstrType::SITOFP:
            // 整型转浮点
            {
                auto result = allocate_fregister();
                value_to_operand[inst.get()] = result;
                bb->add_inst(RVFcvt_s_w::create(result, src));
            }
            break;
        default:
            fprintf(stderr, "[RVTranslator] 未实现的类型转换指令: %d\n", static_cast<int>(inst->get_ins_type()));
            break;
    }
}

void RVTranslator::translate_memset(std::shared_ptr<ir::Memset> memset, RVBasicBlock::Ptr bb) {
    // 检查操作数数量
    auto &operands = memset->get_operands_ref();
    if (operands.size() < 1) {
        fprintf(stderr, "[RVTranslator] 错误：Memset指令操作数不足\n");
        return;
    }
    
    // 检查操作数是否为空
    if (!operands[0]) {
        fprintf(stderr, "[RVTranslator] 错误：Memset指令操作数为空\n");
        return;
    }
    
    // 只考虑局部变量（栈上分配）
    auto base = get_operand(bb, operands[0]); // 地址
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
