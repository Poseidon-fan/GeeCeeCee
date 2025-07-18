#include "rv_translator.hpp"

#include "../../ir/instruction.hpp"
#include "rv_instruction.hpp"
#include "rv_reg_info.hpp"
#include <map>
#include "linked_hash_map.hpp"

namespace backend::riscv {

RVModule* RVTranslator::translate(ir::Module *ir_module) {
    RVTranslator translator(ir_module);
    return translator.run();
}

RVModule* RVTranslator::run() {
    rv_module = new RVModule();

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
            collect_global_float_constants(std::dynamic_pointer_cast<ir::Constant>(init),
                                           collect_global_float_constants);
        }
        // 判断是否为零初始化
        bool is_zero = false;
        if (auto ci = std::dynamic_pointer_cast<ir::ConstantInt>(ir_gv->get_init_value())) {
            is_zero = (ci->get_val() == 0);
        }
        if (is_zero) {
            rv_module->add_bss_variable(new RVGlobalVar(ir_gv.get()));
        } else {
            rv_module->add_global_variable(new RVGlobalVar(ir_gv.get()));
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

    // 记录 IR BasicBlock* 到 RVBasicBlock::Ptr 的映射
    LinkedHashMap<ir::BasicBlock*, RVBasicBlock::Ptr> bb_to_rvbb;
    // 先创建所有 RVBasicBlock 并记录映射
    for (auto &ir_bb : ir_func->get_basic_blocks()) {
        auto label = get_label_name(ir_bb);
        auto rv_bb = current_function->new_block(label);
        bb_to_rvbb[ir_bb.get()] = rv_bb;
    }

    // 同步前驱/后继信息
    for (auto &ir_bb : ir_func->get_basic_blocks()) {
        auto rv_bb = bb_to_rvbb[ir_bb.get()];
        // 前驱
        for (auto &pred_weak : ir_bb->get_predecessors_ref()) {
            if (auto pred = pred_weak.lock()) {
                auto it = bb_to_rvbb.find(pred.get());
                if (it != bb_to_rvbb.end()) {
                    rv_bb->add_pred(it->second);
                }
            }
        }
        // 后继
        for (auto &succ_weak : ir_bb->get_successors_ref()) {
            if (auto succ = succ_weak.lock()) {
                auto it = bb_to_rvbb.find(succ.get());
                if (it != bb_to_rvbb.end()) {
                    rv_bb->add_succ(it->second);
                }
            }
        }
    }

    // 处理函数参数
    auto entry_bb = bb_to_rvbb[ir_func->get_basic_blocks().front().get()];

    // 栈帧分配是在打印时分配的，取回是在translate_ret进行的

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
                entry_bb->add_inst(RVFlw::create(freg, reg_info::get_sp(), RVImmediate::create(stack_offset)));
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
                entry_bb->add_inst(RVLw::create(reg, reg_info::get_sp(), RVImmediate::create(stack_offset)));
                value_to_operand[arg.get()] = reg;
                stack_offset += 4;
            }
        }
    }

    // 翻译所有基本块
    for (auto &ir_bb : ir_func->get_basic_blocks()) {
        auto rv_bb = bb_to_rvbb[ir_bb.get()];
        // Entry block already created, instructions will be added to it.
        if (ir_bb != ir_func->get_basic_blocks().front()) {
            translate_basic_block(ir_bb, rv_bb);
        } else {
            auto rv_bb = current_function->get_blocks().front();
            for (auto &ir_inst : ir_bb->get_instructions()) {
                translate_instruction(ir_inst, rv_bb);
            }
        }
    }

    // --- 插入 sext.w 符号扩展指令 ---
    for (auto &ir_bb : ir_func->get_basic_blocks()) {
        auto rv_bb = bb_to_rvbb[ir_bb.get()];
        auto &insts = rv_bb->get_insts();
        // 注意：遍历时不能直接插入，需先收集要插入的位置
        std::vector<std::pair<size_t, RVVirReg*>> sext_insert_points;
        for (size_t i = 0; i < insts.size(); ++i) {
            auto *ins = insts[i];
            if (ins->get_type() != RVInstType::LW) continue;
            auto *def_reg = ins->get_def();
            if (!def_reg) continue;
            bool need_sext = false;
            for (auto *user : def_reg->get_graph_uses()) {
                // 只考虑 RVInstruction 类型
                if (!user) continue;
                if (user->is64Ins()
                    && user->get_def() && user->get_def() != def_reg) {
                    need_sext = true;
                    break;
                }
            }
            if (need_sext) {
                sext_insert_points.emplace_back(i, static_cast<RVVirReg*>(def_reg));
            }
        }
        // 倒序插入，避免下标混乱
        for (auto it = sext_insert_points.rbegin(); it != sext_insert_points.rend(); ++it) {
            size_t idx = it->first;
            RVVirReg* reg = it->second;
            auto *sext = RVSext_w::create(reg, reg);
            insts.insert(insts.begin() + idx + 1, sext);
            reg->add_graph_use(sext);
        }
    }
}

void RVTranslator::translate_basic_block(std::shared_ptr<ir::BasicBlock> ir_bb, RVBasicBlock::Ptr rv_bb) {
    // 直接在传入的 rv_bb 上翻译基本块中的所有指令
    for (auto &ir_inst : ir_bb->get_instructions()) {
        translate_instruction(ir_inst, rv_bb);
    }
}

void RVTranslator::translate_instruction(std::shared_ptr<ir::Instruction> ir_inst, RVBasicBlock::Ptr bb) {
    // 设置当前基本块，以便在递归调用时能够正确访问
    current_basic_block = bb;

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
        case InstrType::FNEG:
            translate_unary_op(ir_inst, bb);
            break;
        case InstrType::PHI:
            translate_phi(std::dynamic_pointer_cast<ir::Phi>(ir_inst), bb);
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

    switch (inst->get_ins_type()) {
        case ir::Instruction::InstructionType::ADD:
            translate_add(inst, bb);
            break;
        case ir::Instruction::InstructionType::SUB:
            translate_sub(inst, bb);
            break;
        case ir::Instruction::InstructionType::MUL:
            translate_mul(inst, bb);
            break;
        case ir::Instruction::InstructionType::SDIV:
            translate_div(inst, bb);
            break;
        case ir::Instruction::InstructionType::SREM:
            translate_mod(inst, bb);
            break;
        case ir::Instruction::InstructionType::AND:
            translate_and(inst, bb);
            break;
        case ir::Instruction::InstructionType::OR:
            translate_or(inst, bb);
            break;
        case ir::Instruction::InstructionType::XOR:
            translate_xor(inst, bb);
            break;
        case ir::Instruction::InstructionType::SHL:
        case ir::Instruction::InstructionType::LSHR:
        case ir::Instruction::InstructionType::ASHR:
            // 移位操作保持原有实现
            {
                auto operand1 = get_operand(bb, operands[0]);
                auto operand2 = get_operand(bb, operands[1]);
                auto result = allocate_register();
                value_to_operand[inst.get()] = result;

                auto promote_to_reg = [&](RVOperand* op) -> RVOperand* {
                    if (op->get_kind() == RVOperand::Kind::IMM) {
                        auto *reg = allocate_register();
                        bb->add_inst(RVLi::create(reg, op));
                        return reg;
                    }
                    return op;
                };

                operand1 = promote_to_reg(operand1);
                operand2 = promote_to_reg(operand2);

                switch (inst->get_ins_type()) {
                    case ir::Instruction::InstructionType::SHL:
                        bb->add_inst(RVSll::create(result, operand1, operand2));
                        break;
                    case ir::Instruction::InstructionType::LSHR:
                        bb->add_inst(RVSrl::create(result, operand1, operand2));
                        break;
                    case ir::Instruction::InstructionType::ASHR:
                        bb->add_inst(RVSra::create(result, operand1, operand2));
                        break;
                    default:
                        break;
                }
            }
            break;
        // 浮点运算指令
        case ir::Instruction::InstructionType::FADD:
        case ir::Instruction::InstructionType::FSUB:
        case ir::Instruction::InstructionType::FMUL:
        case ir::Instruction::InstructionType::FDIV:
            translate_fbin(inst, bb);
            break;
        default:
            fprintf(stderr, "[RVTranslator] 未实现的二元操作类型: %d\n", static_cast<int>(inst->get_ins_type()));
            break;
    }
}

void RVTranslator::translate_add(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    if (pre_process(inst, false)) {
        return;
    }

    auto &operands = inst->get_operands_ref();
    auto left_val = operands[0];
    auto right_val = operands[1];

    // 如果左操作数是常量，交换左右操作数
    if (std::dynamic_pointer_cast<ir::ConstantInt>(left_val)) {
        std::swap(left_val, right_val);
    }

    auto res_reg = get_res_reg(inst, RVVirReg::RegType::INT_TYPE);
    auto *left = get_reg_only_from_value(bb, left_val);
    auto *right = get_reg_or_imm_from_value(bb, right_val, true);

    if (right->get_kind() == RVOperand::Kind::IMM) {
        auto *imm = dynamic_cast<RVImmediate*>(right);
        if (imm->value() == 0) {
            bb->add_inst(RVMv::create(res_reg, left));
        } else {
            bb->add_inst(RVAddi::create(res_reg, left, right));
        }
    } else {
        bb->add_inst(RVAdd::create(res_reg, left, right));
    }

    value_to_operand[inst.get()] = res_reg;
    predefines[inst.get()] = std::vector<RVInstruction*>();
}

void RVTranslator::translate_sub(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    if (pre_process(inst, false)) {
        return;
    }

    auto &operands = inst->get_operands_ref();
    auto left_val = operands[0];
    auto right_val = operands[1];

    auto res_reg = get_res_reg(inst, RVVirReg::RegType::INT_TYPE);
    auto left = get_reg_only_from_value(bb, left_val);

    // 如果右操作数是常量，将其转换为负数
    if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right_val)) {
        auto neg_val = std::make_shared<ir::ConstantInt>(const_int->get_type(), -const_int->get_val());
        right_val = neg_val;
    }

    auto *right = get_reg_or_imm_from_value(bb, right_val, true);

    if (right->get_kind() == RVOperand::Kind::IMM) {
        auto *imm = dynamic_cast<RVImmediate*>(right);
        if (imm->value() == 0) {
            bb->add_inst(RVMv::create(res_reg, left));
        } else {
            bb->add_inst(RVAddi::create(res_reg, left, right));
        }
    } else {
        bb->add_inst(RVSub::create(res_reg, left, right));
    }

    value_to_operand[inst.get()] = res_reg;
    predefines[inst.get()] = std::vector<RVInstruction*>();
}

void RVTranslator::translate_and(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    if (pre_process(inst, false)) {
        return;
    }

    auto &operands = inst->get_operands_ref();
    auto left_val = operands[0];
    auto right_val = operands[1];

    // 如果左操作数是常量，交换左右操作数
    if (std::dynamic_pointer_cast<ir::ConstantInt>(left_val)) {
        std::swap(left_val, right_val);
    }

    auto *res_reg = get_res_reg(inst, RVVirReg::RegType::INT_TYPE);
    auto *left = get_reg_only_from_value(bb, left_val);
    auto *right = get_reg_or_imm_from_value(bb, right_val, true);

    if (right->get_kind() == RVOperand::Kind::IMM) {
        auto *imm = dynamic_cast<RVImmediate*>(right);
        if (imm->value() == 0) {
            bb->add_inst(RVMv::create(res_reg, left));
        } else {
            bb->add_inst(RVAndi::create(res_reg, left, right));
        }
    } else {
        bb->add_inst(RVAnd::create(res_reg, left, right));
    }

    value_to_operand[inst.get()] = res_reg;
    predefines[inst.get()] = std::vector<RVInstruction*>();
}

void RVTranslator::translate_or(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    if (pre_process(inst, false)) {
        return;
    }

    auto &operands = inst->get_operands_ref();
    auto left_val = operands[0];
    auto right_val = operands[1];

    // 如果左操作数是常量，交换左右操作数
    if (std::dynamic_pointer_cast<ir::ConstantInt>(left_val)) {
        std::swap(left_val, right_val);
    }

    auto *res_reg = get_res_reg(inst, RVVirReg::RegType::INT_TYPE);
    auto *left = get_reg_only_from_value(bb, left_val);
    auto *right = get_reg_or_imm_from_value(bb, right_val, true);

    if (right->get_kind() == RVOperand::Kind::IMM) {
        auto *imm = dynamic_cast<RVImmediate*>(right);
        if (imm->value() == 0) {
            bb->add_inst(RVMv::create(res_reg, left));
        } else {
            bb->add_inst(RVOri::create(res_reg, left, right));
        }
    } else {
        bb->add_inst(RVOr::create(res_reg, left, right));
    }

    value_to_operand[inst.get()] = res_reg;
    predefines[inst.get()] = std::vector<RVInstruction*>();
}

void RVTranslator::translate_xor(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    if (pre_process(inst, false)) {
        return;
    }

    auto &operands = inst->get_operands_ref();
    auto left_val = operands[0];
    auto right_val = operands[1];

    // 如果左操作数是常量，交换左右操作数
    if (std::dynamic_pointer_cast<ir::ConstantInt>(left_val)) {
        std::swap(left_val, right_val);
    }

    auto res_reg = get_res_reg(inst, RVVirReg::RegType::INT_TYPE);
    auto left = get_reg_only_from_value(bb, left_val);
    auto right = get_reg_or_imm_from_value(bb, right_val, true);

    if (right->get_kind() == RVOperand::Kind::IMM) {
        auto imm = dynamic_cast<RVImmediate*>(right);
        if (imm->value() == 0) {
            bb->add_inst(RVMv::create(res_reg, left));
        } else {
            bb->add_inst(RVXori::create(res_reg, left, right));
        }
    } else {
        bb->add_inst(RVXor::create(res_reg, left, right));
    }

    value_to_operand[inst.get()] = res_reg;
    predefines[inst.get()] = std::vector<RVInstruction*>();
}

void RVTranslator::translate_mul(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    if (pre_process(inst, false)) {
        return;
    }

    auto &operands = inst->get_operands_ref();
    auto left_val = operands[0];
    auto right_val = operands[1];

    // 如果左操作数是常量，交换左右操作数
    if (std::dynamic_pointer_cast<ir::ConstantInt>(left_val)) {
        std::swap(left_val, right_val);
    }

    auto res_reg = get_res_reg(inst, RVVirReg::RegType::INT_TYPE);
    auto left = get_reg_only_from_value(bb, left_val);
    auto right = get_reg_or_imm_from_value(bb, right_val, true);

    // 简单的乘法实现，可以后续优化
    if (right->get_kind() == RVOperand::Kind::IMM) {
        auto imm = dynamic_cast<RVImmediate*>(right);
        if (imm->value() == 1) {
            bb->add_inst(RVMv::create(res_reg, left));
        } else if (imm->value() == 0) {
            bb->add_inst(RVLi::create(res_reg, RVImmediate::create(0)));
        } else {
            // 需要将立即数加载到寄存器
            auto right_reg = allocate_register();
            bb->add_inst(RVLi::create(right_reg, right));
            bb->add_inst(RVMul::create(res_reg, left, right_reg));
        }
    } else {
        bb->add_inst(RVMul::create(res_reg, left, right));
    }

    value_to_operand[inst.get()] = res_reg;
    predefines[inst.get()] = std::vector<RVInstruction*>();
}

void RVTranslator::translate_div(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    if (pre_process(inst, false)) {
        return;
    }

    auto &operands = inst->get_operands_ref();
    auto left_val = operands[0];
    auto right_val = operands[1];

    auto res_reg = get_res_reg(inst, RVVirReg::RegType::INT_TYPE);
    auto left = get_reg_only_from_value(bb, left_val);
    auto right = get_reg_or_imm_from_value(bb, right_val, true);

    // 简单的除法实现，可以后续优化
    if (right->get_kind() == RVOperand::Kind::IMM) {
        auto imm = dynamic_cast<RVImmediate*>(right);
        if (imm->value() == 1) {
            bb->add_inst(RVMv::create(res_reg, left));
        } else {
            // 需要将立即数加载到寄存器
            auto right_reg = allocate_register();
            bb->add_inst(RVLi::create(right_reg, right));
            bb->add_inst(RVDiv::create(res_reg, left, right_reg));
        }
    } else {
        bb->add_inst(RVDiv::create(res_reg, left, right));
    }

    value_to_operand[inst.get()] = res_reg;
    predefines[inst.get()] = std::vector<RVInstruction*>();
}

void RVTranslator::translate_mod(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    if (pre_process(inst, false)) {
        return;
    }

    auto &operands = inst->get_operands_ref();
    auto left_val = operands[0];
    auto right_val = operands[1];

    auto res_reg = get_res_reg(inst, RVVirReg::RegType::INT_TYPE);
    auto left = get_reg_only_from_value(bb, left_val);
    auto right = get_reg_or_imm_from_value(bb, right_val, true);

    // 简单的取模实现，可以后续优化
    if (right->get_kind() == RVOperand::Kind::IMM) {
        auto imm = dynamic_cast<RVImmediate*>(right);
        if (imm->value() == 1) {
            bb->add_inst(RVLi::create(res_reg, RVImmediate::create(0)));
        } else {
            // 需要将立即数加载到寄存器
            auto right_reg = allocate_register();
            bb->add_inst(RVLi::create(right_reg, right));
            bb->add_inst(RVRem::create(res_reg, left, right_reg));
        }
    } else {
        bb->add_inst(RVRem::create(res_reg, left, right));
    }

    value_to_operand[inst.get()] = res_reg;
    predefines[inst.get()] = std::vector<RVInstruction*>();
}

void RVTranslator::translate_fbin(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    if (pre_process(inst, false)) {
        return;
    }

    auto &operands = inst->get_operands_ref();
    auto left_val = operands[0];
    auto right_val = operands[1];

    auto res_reg = get_res_reg(inst, RVVirReg::RegType::FLOAT_TYPE);
    auto left = get_reg_only_from_value(bb, left_val);
    auto right = get_reg_only_from_value(bb, right_val);

    switch (inst->get_ins_type()) {
        case ir::Instruction::InstructionType::FADD:
            bb->add_inst(RVFadd::create(res_reg, left, right));
            break;
        case ir::Instruction::InstructionType::FSUB:
            bb->add_inst(RVFsub::create(res_reg, left, right));
            break;
        case ir::Instruction::InstructionType::FMUL:
            bb->add_inst(RVFmul::create(res_reg, left, right));
            break;
        case ir::Instruction::InstructionType::FDIV:
            bb->add_inst(RVFdiv::create(res_reg, left, right));
            break;
        default:
            fprintf(stderr, "[RVTranslator] 未实现的浮点二元操作类型: %d\n", static_cast<int>(inst->get_ins_type()));
            break;
    }

    value_to_operand[inst.get()] = res_reg;
    predefines[inst.get()] = std::vector<RVInstruction*>();
}

void RVTranslator::translate_phi(std::shared_ptr<ir::Phi> phi, RVBasicBlock::Ptr bb) {
    // PHI指令在SSA形式中用于合并来自不同基本块的值
    // 在RISC-V中，我们只需要分配一个寄存器来存储结果
    auto result = allocate_register();
    value_to_operand[phi.get()] = result;
    // PHI指令的具体值会在寄存器分配阶段处理
}

void RVTranslator::translate_unary_op(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    // 检查操作数数量
    auto &operands = inst->get_operands_ref();
    if (operands.size() < 1) {
        fprintf(stderr, "[RVTranslator] 错误：一元操作指令操作数不足\n");
        return;
    }

    // 检查操作数是否为空
    if (!operands[0]) {
        fprintf(stderr, "[RVTranslator] 错误：一元操作指令操作数为空\n");
        return;
    }

    auto operand = get_operand(bb, operands[0]);
    auto result = allocate_register();
    value_to_operand[inst.get()] = result;

    switch (inst->get_ins_type()) {
        case ir::Instruction::InstructionType::FNEG:
            // 浮点取负：使用异或操作
            bb->add_inst(RVXor::create(result, operand, RVImmediate::create(-1)));
            break;
        default:
            fprintf(stderr, "[RVTranslator] 未实现的一元操作类型: %d\n", static_cast<int>(inst->get_ins_type()));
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
        // 检查地址操作数是否是栈位置
        if (addr_op->get_kind() == RVOperand::Kind::STK) {
            auto stk = dynamic_cast<RVStk*>(addr_op);
            bb->add_inst(RVLw::create(result, reg_info::get_sp(), RVImmediate::create(stk->get_offset())));
        } else {
            // 地址是寄存器（GEP的结果），使用寄存器寻址
            bb->add_inst(RVLw::create(result, addr_op, RVImmediate::create(0)));
        }
    } else if (load->get_type()->is_float_ty()) {
        auto f_result = allocate_fregister();
        value_to_operand[load.get()] = f_result;
        if (addr_op->get_kind() == RVOperand::Kind::STK) {
            auto stk = dynamic_cast<RVStk*>(addr_op);
            bb->add_inst(RVFlw::create(f_result, reg_info::get_sp(), RVImmediate::create(stk->get_offset())));
        } else {
            // 地址是寄存器（GEP的结果），使用寄存器寻址
            bb->add_inst(RVFlw::create(f_result, addr_op, RVImmediate::create(0)));
        }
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
        // 检查地址操作数是否是栈位置
        if (addr_op->get_kind() == RVOperand::Kind::STK) {
            auto stk = dynamic_cast<RVStk*>(addr_op);
            bb->add_inst(RVSw::create(reg_info::get_sp(), value_op, RVImmediate::create(stk->get_offset())));
        } else {
            // 地址是寄存器（GEP的结果），使用寄存器寻址
            bb->add_inst(RVSw::create(addr_op, value_op, RVImmediate::create(0)));
        }
    } else if (store->get_operands_ref().at(0)->get_type()->is_float_ty()) {
        if (addr_op->get_kind() == RVOperand::Kind::STK) {
            auto stk = dynamic_cast<RVStk*>(addr_op);
            bb->add_inst(RVFsw::create(reg_info::get_sp(), value_op, RVImmediate::create(stk->get_offset())));
        } else {
            // 地址是寄存器（GEP的结果），使用寄存器寻址
            bb->add_inst(RVFsw::create(addr_op, value_op, RVImmediate::create(0)));
        }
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
            // 只有当返回值不在fa0中时才需要复制
            if (return_val->get_kind() == RVOperand::Kind::REG) {
                auto return_reg = dynamic_cast<RVPhyReg*>(return_val);
                auto fa0_reg = reg_info::get_float_arg_reg(0);
                if (return_reg->get_phys_id() != fa0_reg->get_phys_id()) {
                    bb->add_inst(RVFmv_s::create(reg_info::get_float_arg_reg(0), return_val));
                }
            } else {
                bb->add_inst(RVFmv_s::create(reg_info::get_float_arg_reg(0), return_val));
            }
        } else if (ret->get_operands_ref().at(0)->get_type()->is_integer_ty()) {
            // 只有当返回值不在a0中时才需要复制
            if (return_val->get_kind() == RVOperand::Kind::REG) {
                auto return_reg = dynamic_cast<RVPhyReg*>(return_val);
                auto a0_reg = reg_info::get_arg_reg(0);
                if (return_reg->get_phys_id() != a0_reg->get_phys_id()) {
                    bb->add_inst(RVMv::create(reg_info::get_arg_reg(0), return_val));
                }
            } else {
                bb->add_inst(RVMv::create(reg_info::get_arg_reg(0), return_val));
            }
        } else {
            fprintf(stderr, "[RVTranslator] 未实现的返回类型\n");
        }
    }

    // 添加栈帧恢复指令
    bb->add_inst(RVEpilogue::create());
    // 添加返回指令
    bb->add_inst(RVJr::create(reg_info::get_ra()));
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

RVOperand* RVTranslator::get_operand(RVBasicBlock::Ptr bb, std::shared_ptr<ir::Value> ir_value) {
    // 空指针检查
    if (!ir_value) {
        fprintf(stderr, "[RVTranslator] 错误：尝试获取空指针操作数\n");
        // 返回一个默认寄存器以避免崩溃
        auto reg = allocate_register();
        return reg;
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
        auto *f_const = rv_module->get_or_create_float_const(constant->get_val());
        auto label_name = f_const->getName();

        auto *addr_reg = allocate_register();
        auto *f_dest_reg = allocate_fregister();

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
        // 移除LLVM IR中的@符号，转换为有效的RISC-V符号名
        if (!label_name.empty() && label_name[0] == '@') {
            label_name = label_name.substr(1);
        }
        auto label = RVLabel::create(label_name);
        // 正确使用%hi和%lo加载全局变量地址
        bb->add_inst(RVLui::create(addr_reg, RVHi::create(label)));
        bb->add_inst(RVAddi::create(addr_reg, addr_reg, RVLo::create(label)));
        value_to_operand[ir_value.get()] = addr_reg;
        return addr_reg;
    }

    // 如果是参数
    if (auto arg = std::dynamic_pointer_cast<ir::Argument>(ir_value)) {
        // 参数已经在函数开始时处理，这里应该已经有映射
        if (value_to_operand.find(ir_value.get()) != value_to_operand.end()) {
            return value_to_operand[ir_value.get()];
        } else {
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
    }

    // 如果是指令
    if (auto inst = std::dynamic_pointer_cast<ir::Instruction>(ir_value)) {
        // 指令类型的Value必须已在前序翻译时分配寄存器
        if (value_to_operand.find(ir_value.get()) == value_to_operand.end()) {
            fprintf(stderr, "[RVTranslator] 错误：SSA值未正确传递，指令未分配寄存器！\n");
            assert(false && "SSA值未正确传递，指令未分配寄存器！");
        }

        return value_to_operand[ir_value.get()];
    }

    // 默认分配一个新寄存器
    fprintf(stderr, "[RVTranslator] 警告：未知类型的操作数，分配新寄存器\n");
    auto *reg = allocate_register();
    value_to_operand[ir_value.get()] = reg;
    return reg;
}

RVOperand* RVTranslator::get_reg_only_from_value(RVBasicBlock::Ptr bb, std::shared_ptr<ir::Value> ir_value) {
    // 空指针检查
    if (!ir_value) {
        fprintf(stderr, "[RVTranslator] 错误：尝试获取空指针操作数\n");
        auto *reg = allocate_register();
        return reg;
    }

    // 检查是否是常量
    if (auto constant = std::dynamic_pointer_cast<ir::ConstantInt>(ir_value)) {
        auto *reg = allocate_register();
        auto *imm = RVImmediate::create(constant->get_val());
        bb->add_inst(RVLi::create(reg, imm));
        value_to_operand[ir_value.get()] = reg;
        return reg;
    }

    if (auto constant = std::dynamic_pointer_cast<ir::ConstantFloat>(ir_value)) {
        auto *f_const = rv_module->get_or_create_float_const(constant->get_val());
        auto label_name = f_const->getName();

        auto *addr_reg = allocate_register();
        auto *f_dest_reg = allocate_fregister();

        auto *label = RVLabel::create(label_name);
        bb->add_inst(RVLui::create(addr_reg, label));
        bb->add_inst(RVFlw::create(f_dest_reg, label, addr_reg));

        value_to_operand[ir_value.get()] = f_dest_reg;
        return f_dest_reg;
    }

    // 如果是全局变量
    if (auto gv = std::dynamic_pointer_cast<ir::GlobalVariable>(ir_value)) {
        auto *addr_reg = allocate_register();
        auto label_name = gv->get_name();
        if (!label_name.empty() && label_name[0] == '@') {
            label_name = label_name.substr(1);
        }
        auto *label = RVLabel::create(label_name);
        bb->add_inst(RVLui::create(addr_reg, RVHi::create(label)));
        bb->add_inst(RVAddi::create(addr_reg, addr_reg, RVLo::create(label)));
        value_to_operand[ir_value.get()] = addr_reg;
        return addr_reg;
    }

    // 如果是参数
    if (auto arg = std::dynamic_pointer_cast<ir::Argument>(ir_value)) {
        // 参数已经在函数开始时处理，这里应该已经有映射
        if (value_to_operand.find(ir_value.get()) != value_to_operand.end()) {
            // 为了避免寄存器覆盖问题，我们需要确保返回的寄存器不会被后续指令覆盖
            // 创建一个新的寄存器来保存值
            auto *original_reg = value_to_operand[ir_value.get()];
            auto *new_reg = allocate_register();
            bb->add_inst(RVMv::create(new_reg, original_reg));
            return new_reg;
        } else {
            fprintf(stderr, "[RVTranslator] 警告：未找到参数的映射，分配新寄存器\n");
            if (arg->get_type()->is_float_ty()) {
                auto *reg = allocate_fregister();
                value_to_operand[ir_value.get()] = reg;
                return reg;
            } else {
                auto *reg = allocate_register();
                value_to_operand[ir_value.get()] = reg;
                return reg;
            }
        }
    }

    // 如果是指令，需要递归处理
    if (auto inst = std::dynamic_pointer_cast<ir::Instruction>(ir_value)) {
        // 检查是否已经处理过，避免无限递归
        if (value_to_operand.find(ir_value.get()) != value_to_operand.end()) {
            return value_to_operand[ir_value.get()];
        }

        // 递归翻译指令
        translate_instruction(inst, bb);
        return value_to_operand[ir_value.get()];
    }

    // 默认分配一个新寄存器
    fprintf(stderr, "[RVTranslator] 警告：未知类型的操作数，分配新寄存器\n");
    auto *reg = allocate_register();
    value_to_operand[ir_value.get()] = reg;
    return reg;
}

RVOperand* RVTranslator::get_reg_or_imm_from_value(RVBasicBlock::Ptr bb, std::shared_ptr<ir::Value> ir_value,
                                                   const bool _2048_flag) {
    // 空指针检查
    if (!ir_value) {
        fprintf(stderr, "[RVTranslator] 错误：尝试获取空指针操作数\n");
        auto *reg = allocate_register();
        return reg;
    }

    // 检查是否是常量整数
    if (auto constant = std::dynamic_pointer_cast<ir::ConstantInt>(ir_value)) {
        int value = constant->get_val();
        if (_2048_flag && (value < -2048 || value >= 2048)) {
            // 超出立即数范围，需要加载到寄存器
            auto *reg = allocate_register();
            auto *imm = RVImmediate::create(value);
            bb->add_inst(RVLi::create(reg, imm));
            value_to_operand[ir_value.get()] = reg;
            return reg;
        } else {
            // 在立即数范围内，直接返回立即数
            return RVImmediate::create(value);
        }
    }

    // 其他情况都转换为寄存器
    return get_reg_only_from_value(bb, ir_value);
}

RVVirReg* RVTranslator::allocate_register() {
    return allocate_virtual_register(RVVirReg::RegType::INT_TYPE);
}

RVVirReg* RVTranslator::allocate_fregister() {
    return allocate_virtual_register(RVVirReg::RegType::FLOAT_TYPE);
}

RVVirReg* RVTranslator::allocate_virtual_register(RVVirReg::RegType reg_type) {
    int index;
    if (reg_type == RVVirReg::RegType::INT_TYPE) {
        index = next_virtual_int_reg++;
    } else {
        index = next_virtual_float_reg++;
    }
    return RVVirReg::create(index, reg_type, current_function);
}

RVVirReg* RVTranslator::get_res_reg(std::shared_ptr<ir::Instruction> inst, RVVirReg::RegType reg_type) {
    auto it = value_to_operand.find(inst.get());
    if (it != value_to_operand.end()) {
        auto *vir_reg = dynamic_cast<RVVirReg*>(it->second);
        assert(vir_reg && vir_reg->get_reg_type() == reg_type);
        return vir_reg;
    } else {
        return get_new_vir_reg(reg_type);
    }
}

RVVirReg* RVTranslator::get_new_vir_reg(RVVirReg::RegType reg_type) {
    return allocate_virtual_register(reg_type);
}

bool RVTranslator::pre_process(std::shared_ptr<ir::Instruction> instruction, bool predefine) {
    auto it = predefines.find(instruction.get());
    if (it != predefines.end()) {
        if (!predefine) {
            auto &ins_list = it->second;
            for (auto &ins : ins_list) {
                add_instruction(ins, current_basic_block, false);
            }
        }
        return true;
    }
    return false;
}

void RVTranslator::add_instruction(RVInstruction* inst, RVBasicBlock::Ptr bb, bool predefine) {
    if (predefine) {
        // 在预定义模式下，将指令添加到预定义列表中
        // 这里需要根据具体的实现来调整
        // 暂时使用当前指令的预定义列表
        if (current_basic_block) {
            // 将指令添加到当前基本块的预定义列表中
            // 这个实现可能需要根据具体的需求进行调整
        }
    } else {
        bb->add_inst(inst);
    }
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

    auto *lhs = get_operand(bb, operands[0]);
    auto *rhs = get_operand(bb, operands[1]);

    auto *result = allocate_register();
    value_to_operand[icmp.get()] = result;
    auto cmp_type = icmp->get_cmp_type();
    using CmpType = ir::ICmp::ICmpType;
    switch (cmp_type) {
        case CmpType::EQ: {
            bb->add_inst(RVSubw::create(result, lhs, rhs));
            bb->add_inst(RVSltiu::create(result, result, RVImmediate::create(1)));
            break;
        }
        case CmpType::NE: {
            bb->add_inst(RVSubw::create(result, rhs, lhs));
            bb->add_inst(RVSltu::create(result, reg_info::get_zero(), result));
            break;
        }
        case CmpType::SLT:
            bb->add_inst(RVSlt::create(result, lhs, rhs));
            break;
        case CmpType::SLE: {
            bb->add_inst(RVSubw::create(result, lhs, rhs));
            bb->add_inst(RVSlti::create(result, result, RVImmediate::create(1)));
            break;
        }
        case CmpType::SGT:
            bb->add_inst(RVSlt::create(result, rhs, lhs));
            break;
        case CmpType::SGE: {
            bb->add_inst(RVSubw::create(result, rhs, lhs));
            bb->add_inst(RVSlti::create(result, result, RVImmediate::create(1)));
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
                bb->add_inst(RVFeq::create(tmp, lhs, lhs));  // 检查lhs是否为NaN
                auto tmp2 = allocate_register();
                bb->add_inst(RVFeq::create(tmp2, rhs, rhs));  // 检查rhs是否为NaN
                bb->add_inst(RVAnd::create(result, tmp, tmp2));
            }
            break;
        case FCmpType::UNO:
            // UNO = isNaN(lhs) || isNaN(rhs)
            {
                auto tmp = allocate_register();
                bb->add_inst(RVFeq::create(tmp, lhs, lhs));  // 检查lhs是否为NaN
                auto tmp2 = allocate_register();
                bb->add_inst(RVFeq::create(tmp2, rhs, rhs));  // 检查rhs是否为NaN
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

    // 3. 调用函数（提前构造JAL指令，便于维护used reg）
    auto callee = std::dynamic_pointer_cast<ir::Function>(call->get_operands_ref().at(0));
    if (!callee) {
        fprintf(stderr, "[RVTranslator] 错误：Call指令的callee不是函数\n");
        return;
    }
    auto func_name = callee->get_name();
    // 移除LLVM IR中的@符号，转换为有效的RISC-V符号名
    if (!func_name.empty() && func_name[0] == '@') {
        func_name = func_name.substr(1);
    }
    auto *jal_inst = RVJal::create(reg_info::get_ra(), RVLabel::create(func_name));

    // 1. 参数传递
    int int_arg_idx = 0, float_arg_idx = 0, stack_arg_idx = 0;
    std::vector<RVOperand*> stack_args;
    // call->get_operands_ref().at(0) 是callee
    for (size_t i = 1; i < call->get_operands_ref().size(); ++i) {
        auto &arg = call->get_operands_ref()[i];
        if (!arg) {
            fprintf(stderr, "[RVTranslator] 警告：Call指令参数为空，跳过\n");
            continue;
        }

        if (arg->get_type()->is_float_ty()) {
            if (float_arg_idx < 8) {
                auto *freg = reg_info::get_float_arg_reg(float_arg_idx);
                auto *src = get_operand(bb, arg);
                bb->add_inst(RVFmv_s::create(freg, src));
                // 维护JAL的used reg
                jal_inst->add_call_used_reg(freg);
                float_arg_idx++;
            } else {
                stack_args.push_back(get_operand(bb, arg));
            }
        } else {
            if (int_arg_idx < 8) {
                auto *reg = reg_info::get_arg_reg(int_arg_idx);
                auto *src = get_operand(bb, arg);
                bb->add_inst(RVMv::create(reg, src));
                // 维护JAL的used reg
                jal_inst->add_call_used_reg(reg);
                int_arg_idx++;
            } else {
                stack_args.push_back(get_operand(bb, arg));
            }
        }
    }
    // 2. 栈上传递超出参数
    int stack_offset = 0;
    for (auto &arg : stack_args) {
        bb->add_inst(RVSw::create(reg_info::get_sp(), arg, RVImmediate::create(stack_offset)));
        stack_offset += 4;
    }
    // 3. 调用函数（插入JAL指令）
    bb->add_inst(jal_inst);
    // 4. 处理返回值
    if (call->get_type()->is_integer_ty()) {
        // 直接使用a0作为返回值，避免不必要的寄存器复制
        value_to_operand[call.get()] = reg_info::get_arg_reg(0);
    } else if (call->get_type()->is_float_ty()) {
        // 直接使用fa0作为返回值，避免不必要的寄存器复制
        value_to_operand[call.get()] = reg_info::get_float_arg_reg(0);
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
            size = calculate_array_size(arr_ty);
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

// 递归计算多维数组的总大小
int RVTranslator::calculate_array_size(std::shared_ptr<ir::ArrayType> arr_ty) {
    if (!arr_ty) {
        fprintf(stderr, "[RVTranslator] 错误：ArrayType为空\n");
        return 4;  // 默认返回4字节
    }

    int total_size = 1;
    auto current_type = arr_ty;

    // 递归计算所有维度的大小
    while (current_type && current_type->is_array_ty()) {
        total_size *= current_type->get_size();
        auto element_type = current_type->get_element_type();
        if (!element_type) {
            fprintf(stderr, "[RVTranslator] 错误：数组元素类型为空\n");
            break;
        }
        current_type = std::dynamic_pointer_cast<ir::ArrayType>(element_type);
    }

    // 乘以元素类型的字节数
    if (current_type) {
        int elem_bytes = current_type->bits_num() / 8;
        return total_size * elem_bytes;
    } else {
        // 如果current_type为空，假设是4字节整数
        return total_size * 4;
    }
}

// GEP指令翻译：支持指针+多级偏移寻址
void RVTranslator::translate_gep(std::shared_ptr<ir::Getelementptr> gep, RVBasicBlock::Ptr bb) {
    // 检查操作数数量
    auto &operands = gep->get_operands_ref();
    if (operands.size() < 1) {
        fprintf(stderr, "[RVTranslator] 错误：GEP指令操作数不足\n");
        return;
    }
    if (!operands[0]) {
        fprintf(stderr, "[RVTranslator] 错误：GEP指令操作数为空\n");
        return;
    }
    auto base = get_operand(bb, gep->base_ptr());
    // 只分配一次虚拟寄存器并记录
    auto result = allocate_register();
    value_to_operand[gep.get()] = result;
    RVOperand* addr = base;
    const auto &indexes = gep->get_indexes();
    int n = indexes.size();
    if (n <= 1) {
        if (addr->get_kind() == RVOperand::Kind::STK) {
            auto stk = dynamic_cast<RVStk*>(addr);
            bb->add_inst(RVAddi::create(result, reg_info::get_sp(), RVImmediate::create(stk->get_offset())));
        } else {
            bb->add_inst(RVMv::create(result, addr));
        }
        return;
    }
    // 获取数组类型信息
    auto type = gep->base_ptr()->get_type();
    // 如果是指针类型，取其指向的类型
    if (type->is_pointer_ty()) {
        type = std::dynamic_pointer_cast<ir::PointerType>(type)->get_reference_type();
    }
    // 收集所有维度的信息（从外到内）
    std::vector<int> dim_sizes;
    auto current_type = type;
    while (current_type && current_type->is_array_ty()) {
        auto arr_ty = std::dynamic_pointer_cast<ir::ArrayType>(current_type);

        // ❶ 只 push 这一层真正的长度
        dim_sizes.push_back(arr_ty->get_size());
        current_type = arr_ty->get_element_type();
    }
    // 元素类型的字节数
    int elem_bytes = current_type->bits_num() / 8;
    // 计算每一维的跨度（以元素为单位）
    // 对于 [D0 x [D1 x [D2 x T]]]，stride[0] = D1*D2, stride[1] = D2, stride[2] = 1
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
            // 如果是2的幂，使用左移指令
            if (stride_val > 0 && (stride_val & (stride_val - 1)) == 0) {
                int shift = 0;
                int temp = stride_val;
                while (temp > 1) {
                    temp >>= 1;
                    shift++;
                }
                bb->add_inst(RVSlli::create(tmp, idx, RVImmediate::create(shift)));
            } else {
                // 否则先加载立即数到寄存器，再相乘
                auto stride_reg = allocate_register();
                bb->add_inst(RVLi::create(stride_reg, RVImmediate::create(stride_val)));
                bb->add_inst(RVMul::create(tmp, idx, stride_reg));
            }
        } else {
            bb->add_inst(RVMv::create(tmp, idx));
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
        while ((t & 1) == 0) {
            ++shift;
            t >>= 1;
        }
        if ((1 << shift) == elem_bytes) {
            bb->add_inst(RVSlli::create(tmp_bytes, offset, RVImmediate::create(shift)));
        } else {
            // 先加载立即数到寄存器，再相乘
            auto elem_reg = allocate_register();
            bb->add_inst(RVLi::create(elem_reg, RVImmediate::create(elem_bytes)));
            bb->add_inst(RVMul::create(tmp_bytes, offset, elem_reg));
        }
        offset = tmp_bytes;
    }
    // addr + offset
    // 修复：如果 addr 是 RVStk，则先转为寄存器
    if (addr->get_kind() == RVOperand::Kind::STK) {
        auto stk = dynamic_cast<RVStk*>(addr);
        auto addr_reg = allocate_register();
        bb->add_inst(RVAddi::create(addr_reg, reg_info::get_sp(), RVImmediate::create(stk->get_offset())));
        addr = addr_reg;
    }
    auto final_addr = allocate_register();
    bb->add_inst(RVAdd::create(final_addr, addr, offset));
    bb->add_inst(RVMv::create(result, final_addr));
}

void RVTranslator::translate_conversion(std::shared_ptr<ir::Instruction> inst, RVBasicBlock::Ptr bb) {
    // 检查操作数数量
    auto &operands = inst->get_operands_ref();
    if (operands.size() < 1) {
        fprintf(stderr, "[RVTranslator] 错误：类型转换指令操作数不足\n");
        return;
    }
    if (!operands[0]) {
        fprintf(stderr, "[RVTranslator] 错误：类型转换指令操作数为空\n");
        return;
    }
    using InstrType = ir::Instruction::InstructionType;
    auto src = get_operand(bb, operands[0]);
    // 只分配一次虚拟寄存器并记录
    RVOperand* result;
    switch (inst->get_ins_type()) {
        case InstrType::TRUNC:
        case InstrType::ZEXT:
        case InstrType::BITCAST:
            result = allocate_register();
            value_to_operand[inst.get()] = result;
            bb->add_inst(RVMv::create(result, src));
            break;
        case InstrType::FPTOSI:
            result = allocate_register();
            value_to_operand[inst.get()] = result;
            bb->add_inst(RVFcvt_w_s::create(result, src));
            break;
        case InstrType::SITOFP:
            result = allocate_fregister();
            value_to_operand[inst.get()] = result;
            bb->add_inst(RVFcvt_s_w::create(result, src));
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
    auto base = get_operand(bb, operands[0]);  // 地址
    const int size = memset->get_size();       // 字节数
    const int val = memset->get_val();         // 只考虑val=0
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
