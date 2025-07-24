#include "rv_translator.hpp"

#include "../../ir/instruction.hpp"
#include "rv_instruction.hpp"
#include "rv_reg_info.hpp"
#include <map>
#include "log.hpp"
#include "../../ir/value.hpp"
#include "../../config.hpp"

namespace backend::riscv {

RVModule* RVTranslator::translate(ir::Module *ir_module) {
    RVTranslator translator(ir_module);
    return translator.run();
}

RVModule* RVTranslator::run() {
    // python3 checker.py function -c ../cmake-build-debug/compiler
    rv_module = new RVModule();

    // 翻译所有全局变量
    for (const auto &ir_gv : ir_module->get_global_variables()) {
        translate_global_variable(ir_gv);
    }

    // 处理库函数
    translate_lib_functions();

    // 翻译所有函数
    for (auto &ir_func : ir_module->get_functions()) {
        translate_function(ir_func);
    }

    return rv_module;
}

void RVTranslator::translate_global_variable(const std::shared_ptr<ir::GlobalVariable>& gv) {
    auto init = gv->get_init_value();
    if (std::dynamic_pointer_cast<ir::ConstantFloat>(init)) return;
    // 判断是否为零初始化
    bool is_zero = false;
    // 递归判断常量是否全为0
    std::function<bool(const std::shared_ptr<ir::Constant>&)> is_all_zero;
    is_all_zero = [&](const std::shared_ptr<ir::Constant>& c) -> bool {
        if (auto ci = std::dynamic_pointer_cast<ir::ConstantInt>(c)) {
            return ci->get_val() == 0;
        } else if (auto cf = std::dynamic_pointer_cast<ir::ConstantFloat>(c)) {
            return cf->get_val() == 0.0F;
        } else if (auto arr = std::dynamic_pointer_cast<ir::ConstantArray>(c)) {
            for (const auto &elem : arr->get_vals()) {
                if (!is_all_zero(elem)) return false;
            }
            return true;
        } else if (dynamic_cast<ir::ZeroInitializer *>(c.get())) {
            return true;
        }
        return false;
    };
    if (!init) {
        is_zero = true;
    } else {
        is_zero = is_all_zero(init);
    }
    // 插入到module
    if (is_zero) {
        rv_module->add_bss_variable(new RVGlobalVar(gv.get(), true));
    } else {
        rv_module->add_data_variable(new RVGlobalVar(gv.get(), false));
    }
}

void RVTranslator::translate_function(std::shared_ptr<ir::Function> ir_func) {
    // 创建RISC-V函数
    current_function = rv_module->new_function(ir_func->get_name());
    current_function->set_return_vir_reg(allocate_register());

    // 生成基本块标签映射
    int block_index = 1;
    std::string func_name = ir_func->get_name();
    if (!func_name.empty() && func_name[0] == '@') {
        func_name = func_name.substr(1);
    }
    for (auto &ir_bb : ir_func->get_basic_blocks()) {
        bb_to_label[ir_bb.get()] = func_name + "_block" + std::to_string(block_index++);
    }

    // 记录 IR BasicBlock* 到 RVBasicBlock::Ptr 的映射
    std::unordered_map<ir::BasicBlock*, RVBasicBlock::Ptr> bb_to_rvbb;
    // 先创建所有 RVBasicBlock 并记录映射
    for (auto &ir_bb : ir_func->get_basic_blocks()) {
        auto label = get_label_name(ir_bb);
        auto *rv_bb = current_function->new_block(label);
        bb_to_rvbb[ir_bb.get()] = rv_bb;
    }

    // 同步前驱/后继信息
    for (auto &ir_bb : ir_func->get_basic_blocks()) {
        auto *rv_bb = bb_to_rvbb[ir_bb.get()];
        // 前驱
        for (auto &pred_weak : ir_bb->opt_info.predecessors) {
            if (auto pred = pred_weak.lock()) {
                auto it = bb_to_rvbb.find(pred.get());
                if (it != bb_to_rvbb.end()) {
                    rv_bb->add_pred(it->second);
                }
            }
        }
        // 后继
        for (auto &succ_weak : ir_bb->opt_info.successors) {
            if (auto succ = succ_weak.lock()) {
                auto it = bb_to_rvbb.find(succ.get());
                if (it != bb_to_rvbb.end()) {
                    rv_bb->add_succ(it->second);
                }
            }
        }
    }

    // 处理函数参数
    current_function->translate_args(ir_func->get_arguments_ref(), value_to_operand, bb_to_rvbb[ir_func->get_basic_blocks().front().get()]);

    // 翻译所有基本块
    for (auto &ir_bb : ir_func->get_basic_blocks()) {
        auto *rv_bb = bb_to_rvbb[ir_bb.get()];
        // Entry block already created, instructions will be added to it.
        if (ir_bb != ir_func->get_basic_blocks().front()) {
            translate_basic_block(ir_bb, rv_bb);
        } else {
            auto *rv_bb = current_function->get_blocks().front();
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
            // 只处理虚拟寄存器
            auto *vreg = dynamic_cast<RVVirReg*>(def_reg);
            if (!vreg) continue;
            bool need_sext = false;
            for (auto *user : def_reg->get_graph_uses()) {
                // 只考虑 RVInstruction 类型
                if (!user) continue;
                if ((user->is64Ins() || user->isBranchIns())
                    && user->get_def() && user->get_def() != def_reg) {
                    need_sext = true;
                    break;
                }
            }
            if (need_sext) {
                sext_insert_points.emplace_back(i, vreg);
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
    logger::INFO(ir_inst->to_string());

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
    auto *left = get_operand(bb, left_val);
    auto *right = get_operand_or_imm(bb, right_val, true);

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
    auto left = get_operand(bb, left_val);

    // 如果右操作数是常量，将其转换为负数
    if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right_val)) {
        auto neg_val = std::make_shared<ir::ConstantInt>(const_int->get_type(), -const_int->get_val());
        right_val = neg_val;
    }

    auto *right = get_operand_or_imm(bb, right_val, true);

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
    auto *left = get_operand(bb, left_val);
    auto *right = get_operand_or_imm(bb, right_val, true);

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
    auto *left = get_operand(bb, left_val);
    auto *right = get_operand_or_imm(bb, right_val, true);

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
    auto left = get_operand(bb, left_val);
    auto right = get_operand_or_imm(bb, right_val, true);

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
    auto left = get_operand(bb, left_val);
    auto right = get_operand_or_imm(bb, right_val, true);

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
            bb->add_inst(RVMulw::create(res_reg, left, right_reg));
        }
    } else {
        bb->add_inst(RVMulw::create(res_reg, left, right));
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
    auto left = get_operand(bb, left_val);
    auto right = get_operand_or_imm(bb, right_val, true);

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
    auto left = get_operand(bb, left_val);
    auto right = get_operand_or_imm(bb, right_val, true);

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
    auto left = get_operand(bb, left_val);
    auto right = get_operand(bb, right_val);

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
    // 预处理
    if (pre_process(load, false)) return;

    auto &operands = load->get_operands_ref();
    auto ptr = operands[0];
    auto content_ty = std::dynamic_pointer_cast<ir::PointerType>(ptr->get_type())->get_reference_type();
    bool is_8byte = content_ty->is_pointer_ty() || (content_ty->is_integer_ty() && content_ty->bits_num() == 64);
    RVVirReg* res_reg = nullptr;

    // 1. GEP
    if (std::dynamic_pointer_cast<ir::Getelementptr>(ptr)) {
        if (ptr2offset.find(ptr.get()) == ptr2offset.end() && value_to_operand.find(ptr.get()) == value_to_operand.end()) {
            assert(false && "为什么??");
            if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(ptr)) {
                translate_gep(gep, bb);
            } else {
                assert(false && "[RVTranslator] 不支持的Load指针类型");
            }
        }
        if (ptr2offset.find(ptr.get()) != ptr2offset.end()) {
            assert(false);
            int offset = ptr2offset[ptr.get()];
            if (offset < 2048 && offset >= -2048) {
                if (content_ty->is_float_ty()) {
                    res_reg = get_res_reg(load, RVVirReg::RegType::FLOAT_TYPE);
                    bb->add_inst(RVFld::create(res_reg, reg_info::get_sp(), RVImmediate::create(offset)));
                } else {
                    res_reg = get_res_reg(load, RVVirReg::RegType::INT_TYPE);
                    if (is_8byte) {
                        bb->add_inst(RVLd::create(res_reg, reg_info::get_sp(), RVImmediate::create(offset)));
                    } else {
                        auto *load_inst = RVLw::create(res_reg, reg_info::get_sp(), RVImmediate::create(offset));
                        logger::INFO("case 1: " + load_inst->to_string());
                        bb->add_inst(load_inst);
                    }
                }
            } else {
                auto assist_reg = allocate_register();
                bb->add_inst(RVLi::create(assist_reg, RVImmediate::create(offset)));
                bb->add_inst(RVAdd::create(assist_reg, reg_info::get_sp(), assist_reg));
                if (content_ty->is_float_ty()) {
                    res_reg = get_res_reg(load, RVVirReg::RegType::FLOAT_TYPE);
                    bb->add_inst(RVFld::create(res_reg, assist_reg, RVImmediate::create(0)));
                } else { 
                    // 整数 或 指针
                    res_reg = get_res_reg(load, RVVirReg::RegType::INT_TYPE);
                    if (is_8byte) {
                        bb->add_inst(RVLd::create(res_reg, assist_reg, RVImmediate::create(0)));
                    } else {
                        auto *load_inst = RVLw::create(res_reg, assist_reg, RVImmediate::create(0));
                        logger::INFO("case 2: " + load_inst->to_string());
                        bb->add_inst(load_inst);
                    }
                }
            }
        } else {
            auto base_reg = value_to_operand[ptr.get()];
            if (content_ty->is_float_ty()) {
                res_reg = get_res_reg(load, RVVirReg::RegType::FLOAT_TYPE);
                bb->add_inst(RVFld::create(res_reg, base_reg, RVImmediate::create(0)));
            } else {
                res_reg = get_res_reg(load, RVVirReg::RegType::INT_TYPE);
                if (is_8byte) {
                    bb->add_inst(RVLd::create(res_reg, base_reg, RVImmediate::create(0)));
                } else {
                    auto *load_inst = RVLw::create(res_reg, base_reg, RVImmediate::create(0));
                    logger::INFO("case 3: " + load_inst->to_string());
                    bb->add_inst(load_inst);
                }
            }
        }
    }
    // 2. GlobalVar
    else if (auto gv = std::dynamic_pointer_cast<ir::GlobalVariable>(ptr)) {
        std::string label_name = gv->get_name();
        if (!label_name.empty() && label_name[0] == '@') label_name = label_name.substr(1);
        auto label = RVLabel::create(label_name);
        auto assist_reg = allocate_register();
        bb->add_inst(RVLui::create(assist_reg, RVHi::create(label)));
        if (content_ty->is_float_ty()) {
            res_reg = get_res_reg(load, RVVirReg::RegType::FLOAT_TYPE);
            bb->add_inst(RVFlw::create(res_reg, assist_reg, RVLo::create(label)));
        } else {
            res_reg = get_res_reg(load, RVVirReg::RegType::INT_TYPE);
            auto *load_inst = RVLw::create(res_reg, assist_reg, RVLo::create(label));
            logger::INFO("case 4: " + load_inst->to_string());
            bb->add_inst(load_inst);
        }
    }
    // 3. Alloca
    else if (auto alloca = std::dynamic_pointer_cast<ir::Alloca>(ptr)) {
        int offset = 0;
        if (current_function) offset = -current_function->get_alloca_inst_offset(alloca.get());
        if (offset < 2048 && offset >= -2048) {
            if (content_ty->is_float_ty()) {
                res_reg = get_res_reg(load, RVVirReg::RegType::FLOAT_TYPE);
                if (is_8byte) {
                    bb->add_inst(RVFld::create(res_reg, reg_info::get_sp(), RVImmediate::create(offset)));
                } else {
                    bb->add_inst(RVFlw::create(res_reg, reg_info::get_sp(), RVImmediate::create(offset)));
                }
            } else {
                res_reg = get_res_reg(load, RVVirReg::RegType::INT_TYPE);
                if (is_8byte) {
                    bb->add_inst(RVLd::create(res_reg, reg_info::get_sp(), RVImmediate::create(offset)));
                } else {
                    auto *load_inst = RVLw::create(res_reg, reg_info::get_sp(), RVImmediate::create(offset));
                    logger::INFO("case 5: " + load_inst->to_string());
                    bb->add_inst(load_inst);
                }
            }
        } else {
            auto assist_reg = allocate_register();
            bb->add_inst(RVLi::create(assist_reg, RVImmediate::create(offset)));
            bb->add_inst(RVAdd::create(assist_reg, reg_info::get_sp(), assist_reg));
            if (content_ty->is_float_ty()) {
                res_reg = get_res_reg(load, RVVirReg::RegType::FLOAT_TYPE);
                if (is_8byte) {
                    bb->add_inst(RVFld::create(res_reg, assist_reg, RVImmediate::create(0)));
                } else {
                    bb->add_inst(RVFlw::create(res_reg, assist_reg, RVImmediate::create(0)));
                }
            } else {
                res_reg = get_res_reg(load, RVVirReg::RegType::INT_TYPE);
                if (is_8byte) {
                    bb->add_inst(RVLd::create(res_reg, assist_reg, RVImmediate::create(0)));
                } else {
                    auto *load_inst = RVLw::create(res_reg, assist_reg, RVImmediate::create(0));
                    logger::INFO("case 6: " + load_inst->to_string());
                    bb->add_inst(load_inst);
                }
            }
        }
    }
    // 4. Argument/Phi
    else if (std::dynamic_pointer_cast<ir::Argument>(ptr) || std::dynamic_pointer_cast<ir::Phi>(ptr)) {
        auto assist_reg = get_operand(bb, ptr);
        if (content_ty->is_float_ty()) {
            res_reg = get_res_reg(load, RVVirReg::RegType::FLOAT_TYPE);
            if (is_8byte) {
                bb->add_inst(RVFld::create(res_reg, assist_reg, RVImmediate::create(0)));
            } else {
                bb->add_inst(RVFlw::create(res_reg, assist_reg, RVImmediate::create(0)));
            }
        } else {
            res_reg = get_res_reg(load, RVVirReg::RegType::INT_TYPE);
            if (is_8byte) {
                bb->add_inst(RVLd::create(res_reg, assist_reg, RVImmediate::create(0)));
            } else {
                auto *load_inst = RVLw::create(res_reg, assist_reg, RVImmediate::create(0));
                logger::INFO("case 7: " + load_inst->to_string());
                bb->add_inst(load_inst);
            }
        }
    }
    // 5. 其他
    else {
        logger::INFO(ptr->to_string());
        assert(false && "[RVTranslator] 不支持的Load指针类型");
    }
    value_to_operand[load.get()] = res_reg;
}

void RVTranslator::translate_store(std::shared_ptr<ir::Store> store, RVBasicBlock::Ptr bb) {
    if (pre_process(store, false)) {
        return;
    }
    auto &operands = store->get_operands_ref();
    auto *value_op = get_operand(bb, operands[0]);
    auto ptr = operands[1];
    auto content_ty = std::dynamic_pointer_cast<ir::PointerType>(ptr->get_type())->get_reference_type();
    bool is_8byte = content_ty->is_pointer_ty() || (content_ty->is_integer_ty() && content_ty->bits_num() == 64);
    // 1. GEP
    if (std::dynamic_pointer_cast<ir::Getelementptr>(ptr)) {
        if (ptr2offset.find(ptr.get()) == ptr2offset.end() && value_to_operand.find(ptr.get()) == value_to_operand.end()) {
            if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(ptr)) {
                translate_gep(gep, bb);
            } else {
                assert(false && "[RVTranslator] 不支持的Store指针类型");
            }
        }
        if (ptr2offset.find(ptr.get()) != ptr2offset.end()) {
            assert(false);
            int offset = ptr2offset[ptr.get()];
            if (offset < 2048 && offset >= -2048) {
                if (content_ty->is_float_ty()) {
                    if (is_8byte) {
                        assert(false);
                        bb->add_inst(RVFsd::create(reg_info::get_sp(), value_op, RVImmediate::create(offset)));
                    } else {
                        bb->add_inst(RVFsw::create(reg_info::get_sp(), value_op, RVImmediate::create(offset)));
                    }
                } else {
                    if (is_8byte) {
                        bb->add_inst(RVSd::create(reg_info::get_sp(), value_op, RVImmediate::create(offset)));
                    } else {
                        bb->add_inst(RVSw::create(reg_info::get_sp(), value_op, RVImmediate::create(offset)));
                    }
                }
            } else {
                auto assist_reg = allocate_register();
                bb->add_inst(RVLi::create(assist_reg, RVImmediate::create(offset)));
                bb->add_inst(RVAdd::create(assist_reg, reg_info::get_sp(), assist_reg));
                if (content_ty->is_float_ty()) {
                    if (is_8byte) {
                        assert(false);
                        bb->add_inst(RVFsd::create(assist_reg, value_op, RVImmediate::create(0)));
                    } else {
                        bb->add_inst(RVFsw::create(assist_reg, value_op, RVImmediate::create(0)));
                    }
                } else {
                    if (is_8byte) {
                        bb->add_inst(RVSd::create(assist_reg, value_op, RVImmediate::create(0)));
                    } else {
                        bb->add_inst(RVSw::create(assist_reg, value_op, RVImmediate::create(0)));
                    }
                }
            }
        } else {
            auto base_reg = value_to_operand[ptr.get()];
            if (content_ty->is_float_ty()) {
                if (is_8byte) {
                    assert(false);
                    bb->add_inst(RVFsd::create(base_reg, value_op, RVImmediate::create(0)));
                } else {
                    bb->add_inst(RVFsw::create(base_reg, value_op, RVImmediate::create(0)));
                }
            } else {
                if (is_8byte) {
                    bb->add_inst(RVSd::create(base_reg, value_op, RVImmediate::create(0)));
                } else {
                    bb->add_inst(RVSw::create(base_reg, value_op, RVImmediate::create(0)));
                }
            }
        }
        return;
    }
    // 2. GlobalVar
    if (auto gv = std::dynamic_pointer_cast<ir::GlobalVariable>(ptr)) {
        auto label_name = gv->get_name();
        if (!label_name.empty() && label_name[0] == '@') {
            label_name = label_name.substr(1);
        }
        auto *assist_reg = allocate_register();
        auto *label = RVLabel::create(label_name);
        bb->add_inst(RVLui::create(assist_reg, RVHi::create(label)));
        if (content_ty->is_float_ty()) {
            if (is_8byte) {
                assert(false);
                bb->add_inst(RVFsd::create(assist_reg, value_op, RVLo::create(label)));
            } else {
                bb->add_inst(RVFsw::create(assist_reg, value_op, RVLo::create(label)));
            }
        } else {
            if (is_8byte) {
                bb->add_inst(RVSd::create(assist_reg, value_op, RVLo::create(label)));
            } else {
                bb->add_inst(RVSw::create(assist_reg, value_op, RVLo::create(label)));
            }
        }
        return;
    }
    // 3. Alloca
    if (auto alloca = std::dynamic_pointer_cast<ir::Alloca>(ptr)) {
        int offset = 0;
        if (current_function) {
            offset = -current_function->get_alloca_inst_offset(alloca.get());
        }
        if (offset < 2048 && offset >= -2048) {
            if (content_ty->is_float_ty()) {
                if (is_8byte) {
                    assert(false);
                    bb->add_inst(RVFsd::create(reg_info::get_sp(), value_op, RVImmediate::create(offset)));
                } else {
                    bb->add_inst(RVFsw::create(reg_info::get_sp(), value_op, RVImmediate::create(offset)));
                }
            } else {
                if (is_8byte) {
                    bb->add_inst(RVSd::create(reg_info::get_sp(), value_op, RVImmediate::create(offset)));
                } else {
                    bb->add_inst(RVSw::create(reg_info::get_sp(), value_op, RVImmediate::create(offset)));
                }
            }
        } else {
            auto *assist_reg = allocate_register();
            bb->add_inst(RVLi::create(assist_reg, RVImmediate::create(offset)));
            bb->add_inst(RVAdd::create(assist_reg, reg_info::get_sp(), assist_reg));
            if (content_ty->is_float_ty()) {
                if (is_8byte) {
                    assert(false);
                    bb->add_inst(RVFsd::create(assist_reg, value_op, RVImmediate::create(0)));
                } else {
                    bb->add_inst(RVFsw::create(assist_reg, value_op, RVImmediate::create(0)));
                }
            } else {
                if (is_8byte) {
                    bb->add_inst(RVSd::create(assist_reg, value_op, RVImmediate::create(0)));
                } else {
                    bb->add_inst(RVSw::create(assist_reg, value_op, RVImmediate::create(0)));
                }
            }
        }
        return;
    }
    // 4. Argument/Phi
    if (std::dynamic_pointer_cast<ir::Argument>(ptr) || std::dynamic_pointer_cast<ir::Phi>(ptr)) {
        auto *assist_reg = get_operand(bb, ptr);
        if (content_ty->is_float_ty()) {
            if (is_8byte) {
                assert(false);
                bb->add_inst(RVFsd::create(assist_reg, value_op, RVImmediate::create(0)));
            } else {
                bb->add_inst(RVFsw::create(assist_reg, value_op, RVImmediate::create(0)));
            }
        } else {
            if (is_8byte) {
                bb->add_inst(RVSd::create(assist_reg, value_op, RVImmediate::create(0)));
            } else {
                bb->add_inst(RVSw::create(assist_reg, value_op, RVImmediate::create(0)));
            }
        }
        return;
    }
    logger::INFO("[RVTranslator] 未实现的Store指针类型");
}

void RVTranslator::translate_ret(const std::shared_ptr<ir::Ret> &ret, RVBasicBlock::Ptr bb) {
    if (!ret->get_operands_ref().empty()) {
        auto ret_val = ret->get_operands_ref().at(0);
        // 整数常量
        if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(ret_val)) {
            bb->add_inst(RVLi::create(reg_info::get_arg_reg(0), RVImmediate::create(const_int->get_val())));
        } else if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(ret_val)) {
            // 浮点常量
            auto *f_const = rv_module->get_or_create_float_const(const_float->get_val());
            auto label_name = f_const->getName();
            auto *assist_reg = allocate_register();
            bb->add_inst(RVLui::create(assist_reg, RVHi::create(RVLabel::create(label_name))));
            bb->add_inst(RVFlw::create(reg_info::get_float_arg_reg(0), assist_reg, RVLo::create(RVLabel::create(label_name))));
        } else {
            auto return_val = get_operand(bb, ret_val);
            if (ret_val->get_type()->is_integer_ty()) {
                bb->add_inst(RVMv::create(reg_info::get_arg_reg(0), return_val));
            } else if (ret_val->get_type()->is_float_ty()) {
                bb->add_inst(RVFmv_s::create(reg_info::get_float_arg_reg(0), return_val));
            } else {
                fprintf(stderr, "[RVTranslator] 未实现的返回类型\n");
            }
        }
    }
    bb->add_inst(RVMv::create(reg_info::get_ra(), current_function->get_return_vir_reg()));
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

// 采用延迟加载的方式，在需要的时候再分配寄存器
RVOperand* RVTranslator::get_operand(RVBasicBlock::Ptr bb, std::shared_ptr<ir::Value> ir_value) {
    // 检查是否是常量
    if (auto constant = std::dynamic_pointer_cast<ir::ConstantInt>(ir_value)) {
        auto *reg = allocate_register();
        auto *imm = RVImmediate::create(constant->get_val());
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
        bb->add_inst(RVLui::create(addr_reg, RVHi::create(label)));
        bb->add_inst(RVFlw::create(f_dest_reg, addr_reg, RVLo::create(label)));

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
        }
        // 获取参数在栈上的偏移
        int offset = 0;
        if (current_function) {
            offset = -current_function->get_arg_offset(arg.get());
        }
        // 判断偏移是否在[-2048, 2048)
        if (offset >= -2048 && offset < 2048) {
            if (arg->get_type()->is_pointer_ty()) {
                auto *reg = allocate_register();
                bb->add_inst(RVLd::create(reg, reg_info::get_sp(), RVImmediate::create(offset)));
                value_to_operand[ir_value.get()] = reg;
                return reg;
            }
            if (arg->get_type()->is_float_ty()) {
                auto *reg = allocate_fregister();
                bb->add_inst(RVFlw::create(reg, reg_info::get_sp(), RVImmediate::create(offset)));
                value_to_operand[ir_value.get()] = reg;
                return reg;
            }
            auto *reg = allocate_register();
            bb->add_inst(RVLw::create(reg, reg_info::get_sp(), RVImmediate::create(offset)));
            value_to_operand[ir_value.get()] = reg;
            return reg;
        }
        if (arg->get_type()->is_pointer_ty()) {
            auto *reg = allocate_register();
            bb->add_inst(RVLi::create(reg, RVImmediate::create(offset)));
            bb->add_inst(RVAdd::create(reg, reg_info::get_sp(), reg));
            bb->add_inst(RVLd::create(reg, reg, RVImmediate::create(0)));
            value_to_operand[ir_value.get()] = reg;
            return reg;
        }
        if (arg->get_type()->is_float_ty()) {
            auto *reg = allocate_fregister();
            auto *vir_reg = allocate_register();
            bb->add_inst(RVLi::create(vir_reg, RVImmediate::create(offset)));
            bb->add_inst(RVAdd::create(vir_reg, reg_info::get_sp(), vir_reg));
            bb->add_inst(RVFlw::create(reg, vir_reg, RVImmediate::create(0)));
            value_to_operand[ir_value.get()] = reg;
            return reg;
        }
        auto *reg = allocate_register();
        bb->add_inst(RVLi::create(reg, RVImmediate::create(offset)));
        bb->add_inst(RVAdd::create(reg, reg_info::get_sp(), reg));
        bb->add_inst(RVLw::create(reg, reg, RVImmediate::create(0)));
        value_to_operand[ir_value.get()] = reg;
        return reg;
    }

    // alloca
    if (auto alloca = std::dynamic_pointer_cast<ir::Alloca>(ir_value)) {
        if (value_to_operand.find(ir_value.get()) != value_to_operand.end()) {
            return value_to_operand[ir_value.get()];
        }
        int offset = 0;
        if (current_function) {
            offset = -current_function->get_alloca_inst_offset(alloca.get());
        }
        RVVirReg* res_reg = allocate_register();
        if (offset >= -2048 && offset < 2048) {
            bb->add_inst(RVAddi::create(res_reg, reg_info::get_sp(), RVImmediate::create(offset)));
        } else {
            bb->add_inst(RVLi::create(res_reg, RVImmediate::create(offset)));
            bb->add_inst(RVAdd::create(res_reg, reg_info::get_sp(), res_reg));
        }
        value_to_operand[ir_value.get()] = res_reg;
        return res_reg;
    }

    // 如果是指令
    if (auto inst = std::dynamic_pointer_cast<ir::Instruction>(ir_value)) {
        // 1. GEP
        if (ptr2offset.count(ir_value.get())) {
            assert(false);
            int offset = ptr2offset[ir_value.get()];
            auto *reg = allocate_register();
            if (offset < 2048 && offset >= -2048) {
                bb->add_inst(RVAddi::create(reg, reg_info::get_sp(), RVImmediate::create(offset)));
            } else {
                bb->add_inst(RVLi::create(reg, RVImmediate::create(offset)));
                bb->add_inst(RVAdd::create(reg, reg_info::get_sp(), reg));
            }
            value_to_operand[ir_value.get()] = reg;
            return reg;
        }
        // 2. 如果已分配寄存器，直接返回
        if (value_to_operand.find(ir_value.get()) != value_to_operand.end()) {
            return value_to_operand[ir_value.get()];
        }
        // 3. PHI指令特殊处理
        if (auto phi = std::dynamic_pointer_cast<ir::Phi>(inst)) {
            auto reg_type = phi->get_type()->is_float_ty() ? RVVirReg::RegType::FLOAT_TYPE : RVVirReg::RegType::INT_TYPE;
            auto *reg = allocate_virtual_register(reg_type);
            value_to_operand[ir_value.get()] = reg;
            return reg;
        }
        // 4. 递归解析指令（如未分配寄存器）
        // 这里需要递归调用translate_instruction，预定义模式下不插入指令，仅分配寄存器
        // translate_instruction(inst, bb);
        // if (value_to_operand.find(ir_value.get()) != value_to_operand.end()) {
        //     return value_to_operand[ir_value.get()];
        // }
        // 兜底：报错
        logger::INFO(inst->to_string());
        fprintf(stderr, "[RVTranslator] 错误：SSA值未正确传递，指令未分配寄存器！\n");
        assert(false && "SSA值未正确传递，指令未分配寄存器！");
    }

    logger::INFO("get_operand: " + ir_value->to_string());
    assert(false);
    auto *reg = allocate_register();
    value_to_operand[ir_value.get()] = reg;
    return reg;
}

RVOperand* RVTranslator::get_operand_or_imm(RVBasicBlock::Ptr bb, std::shared_ptr<ir::Value> ir_value, const bool _2048_flag) {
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
        }
        // 在立即数范围内，直接返回立即数
        return RVImmediate::create(value);
    }

    // 其他情况都转换为寄存器
    return get_operand(bb, ir_value);
}

RVVirReg* RVTranslator::allocate_register() {
    return allocate_virtual_register(RVVirReg::RegType::INT_TYPE);
}

RVVirReg* RVTranslator::allocate_fregister() {
    return allocate_virtual_register(RVVirReg::RegType::FLOAT_TYPE);
}

RVVirReg* RVTranslator::allocate_virtual_register(RVVirReg::RegType reg_type) {
    return RVVirReg::create(current_function->get_next_vreg_index(), reg_type, current_function);
}

RVVirReg* RVTranslator::get_res_reg(std::shared_ptr<ir::Instruction> inst, RVVirReg::RegType reg_type) {
    auto it = value_to_operand.find(inst.get());
    if (it != value_to_operand.end()) {
        auto *vir_reg = dynamic_cast<RVVirReg*>(it->second);
        assert(vir_reg && vir_reg->get_reg_type() == reg_type);
        return vir_reg;
    }
    return get_new_vir_reg(reg_type);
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
    // 预处理（如有）
    if (pre_process(call, false)) {
        return;
    }
    // 1. 获取被调用函数
    auto callee = std::dynamic_pointer_cast<ir::Function>(call->get_operands_ref().at(0));
    if (!callee) {
        fprintf(stderr, "[RVTranslator] 错误：Call指令的callee不是函数\n");
        return;
    }
    std::string func_name = callee->get_name();
    if (!func_name.empty() && func_name[0] == '@') {
        func_name = func_name.substr(1);
    }
    auto *jal_inst = RVJal::create(reg_info::get_ra(), RVLabel::create(func_name));

    int stack_cur = 0, int_cur = 0, float_cur = 0;
    // 2. 参数传递
    for (size_t i = 1; i < call->get_operands_ref().size(); ++i) {
        auto &arg = call->get_operands_ref()[i];
        if (!arg) continue;
        // 浮点参数
        if (arg->get_type()->is_float_ty()) {
            if (float_cur < 8) {
                if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(arg)) {
                    // 浮点常量，加载到寄存器再传递
                    auto *f_const = rv_module->get_or_create_float_const(const_float->get_val());
                    auto label_name = f_const->getName();
                    auto *reg1 = allocate_register();
                    bb->add_inst(RVLui::create(reg1, RVHi::create(RVLabel::create(label_name))));
                    auto *reg2 = reg_info::get_float_arg_reg(float_cur);
                    bb->add_inst(RVFlw::create(reg2, reg1, RVLo::create(RVLabel::create(label_name))));
                    jal_inst->add_call_used_reg(reg2);
                } else if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(arg)) {
                    assert(false && "不支持将int常量作为float参数");
                } else {
                    auto *arg_reg = reg_info::get_float_arg_reg(float_cur);
                    auto *reg = get_operand(bb, arg);
                    bb->add_inst(RVFmv_s::create(arg_reg, reg));
                    jal_inst->add_call_used_reg(arg_reg);
                }
            } else {
                stack_cur++;
                int offset = stack_cur * 8;
                if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(arg)) {
                    auto *f_const = rv_module->get_or_create_float_const(const_float->get_val());
                    auto label_name = f_const->getName();
                    auto *reg1 = allocate_register();
                    bb->add_inst(RVLui::create(reg1, RVHi::create(RVLabel::create(label_name))));
                    auto *reg2 = reg_info::get_float_arg_reg(float_cur);
                    bb->add_inst(RVFlw::create(reg2, reg1, RVLo::create(RVLabel::create(label_name))));
                    auto *reg = allocate_register();
                    bb->add_inst(RVLi::create(reg, RVStackFixer::create(current_function, offset)));
                    bb->add_inst(RVSub::create(reg, reg_info::get_sp(), reg));
                    bb->add_inst(RVFsd::create(reg, reg2, RVImmediate::create(0)));
                } else if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(arg)) {
                    assert(false && "不支持将int常量作为float参数");
                } else {
                    auto *reg = get_operand(bb, arg);
                    auto *off_reg = allocate_register();
                    bb->add_inst(RVLi::create(off_reg, RVStackFixer::create(current_function, offset)));
                    bb->add_inst(RVSub::create(off_reg, reg_info::get_sp(), off_reg));
                    bb->add_inst(RVFsd::create(off_reg, reg, RVImmediate::create(0)));
                }
            }
            float_cur++;
        } else { // 整数/指针参数
            if (int_cur < 8) {
                auto *reg = reg_info::get_arg_reg(int_cur);
                jal_inst->add_call_used_reg(reg);
                if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(arg)) {
                    bb->add_inst(RVLi::create(reg, RVImmediate::create(const_int->get_val())));
                } else if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(arg)) {
                    assert(false && "不支持将float常量作为int参数");
                } else if (auto gv = std::dynamic_pointer_cast<ir::GlobalVariable>(arg)) {
                    std::string label_name = gv->get_name();
                    if (!label_name.empty() && label_name[0] == '@') label_name = label_name.substr(1);
                    bb->add_inst(RVLui::create(reg, RVHi::create(RVLabel::create(label_name))));
                    bb->add_inst(RVAddi::create(reg, reg, RVLo::create(RVLabel::create(label_name))));
                } else {
                    auto *vir_reg = get_operand(bb, arg);
                    bb->add_inst(RVMv::create(reg, vir_reg));
                }
            } else {
                stack_cur++;
                int offset = stack_cur * 8;
                auto *vir_reg = get_operand(bb, arg);
                auto *assist_reg = allocate_register();
                bb->add_inst(RVLi::create(assist_reg, RVStackFixer::create(current_function, offset)));
                bb->add_inst(RVSub::create(assist_reg, reg_info::get_sp(), assist_reg));
                bb->add_inst(RVSd::create(assist_reg, vir_reg, RVImmediate::create(0)));
            }
            int_cur++;
        }
    }

    // 3. 调用前栈指针调整
    auto *reg_up = reg_info::get_cpu_reg(9); // x9
    bb->add_inst(RVLi::create(reg_up, RVStackFixer::create(current_function, 0)));
    bb->add_inst(RVSub::create(reg_info::get_sp(), reg_info::get_sp(), reg_up));
    // 4. 插入JAL
    bb->add_inst(jal_inst);
    // 5. 恢复栈指针
    bb->add_inst(RVAdd::create(reg_info::get_sp(), reg_info::get_sp(), reg_up));
    // 6. 处理返回值
    if (callee->get_return_type()->is_float_ty()) {
        // logger::INFO(call->to_string() + "55555");
        auto *res_reg = get_res_reg(call, RVVirReg::RegType::FLOAT_TYPE);
        bb->add_inst(RVFmv_s::create(res_reg, reg_info::get_float_arg_reg(0)));
        value_to_operand[call.get()] = res_reg;
    } else if (callee->get_return_type()->is_integer_ty()) {
        // logger::INFO(call->to_string() + "6666");
        auto *res_reg = get_res_reg(call, RVVirReg::RegType::INT_TYPE);
        bb->add_inst(RVMv::create(res_reg, reg_info::get_arg_reg(0)));
        value_to_operand[call.get()] = res_reg;
    }
}

void RVTranslator::translate_alloca(std::shared_ptr<ir::Alloca> alloca, RVBasicBlock::Ptr bb) {
    // 不预先存在寄存器里, 先存个信息, 用到再加载出来
    current_function->alloc_stack(alloca.get());
}

// GEP指令翻译：支持指针+多级偏移寻址
void RVTranslator::translate_gep(std::shared_ptr<ir::Getelementptr> gep, RVBasicBlock::Ptr bb) {
    if (pre_process(gep, false)) return;
    auto indexes = gep->get_indexes();
    auto base = get_operand(bb, gep->base_ptr());
    auto result = allocate_register();
    value_to_operand[gep.get()] = result;
    int n = indexes.size();

    // 获取数组类型信息
    auto type = gep->base_ptr()->get_type();
    if (type->is_pointer_ty()) {
        // logger::INFO(gep->to_string());
        type = std::dynamic_pointer_cast<ir::PointerType>(type)->get_reference_type();
        // logger::INFO(type->to_string());
    }
    // 收集所有维度的信息（从外到内）
    std::vector<int> dim_sizes;
    auto current_type = type;
    while (current_type && current_type->is_array_ty()) {
        // logger::INFO("current_type: ", current_type->to_string());
        auto arr_ty = std::dynamic_pointer_cast<ir::ArrayType>(current_type);
        dim_sizes.push_back(arr_ty->get_size());
        // logger::INFO(arr_ty->get_size());
        current_type = arr_ty->get_element_type();
    }
    // 元素类型的字节数
    int elem_bytes = current_type->bits_num() / 8;
    // 计算每一维的跨度（以元素为单位）
    std::vector<int> strides(dim_sizes.size() + 1, 1);
    for (int i = dim_sizes.size() - 1; i >= 0; --i) {
        strides[i] = strides[i + 1] * dim_sizes[i];
        // logger::INFO(strides[i]);
    }
    // 计算偏移
    RVVirReg* offset = nullptr;
    for (int i = 0; i < indexes.size(); ++i) {
        // 如果index为常数0，跳过
        auto idx_const = std::dynamic_pointer_cast<ir::ConstantInt>(indexes[i]);
        if (idx_const && idx_const->get_val() == 0) continue;
        auto idx = get_operand(bb, indexes[i]);
        int stride_val = strides[i];
        auto tmp = allocate_register();
        if (stride_val != 1) {
            // 如果偏移是2的幂，使用左移指令
            if (stride_val > 0 && (stride_val & (stride_val - 1)) == 0) {
                int shift = 0;
                int temp = stride_val;
                while (temp > 1) {
                    temp >>= 1;
                    shift++;
                }
                bb->add_inst(RVSlli::create(tmp, idx, RVImmediate::create(shift)));
            } else {
                bb->add_inst(RVLi::create(tmp, RVImmediate::create(stride_val)));
                bb->add_inst(RVMul::create(tmp, idx, tmp));
            }
        } else {
            bb->add_inst(RVMv::create(tmp, idx));
        }
        if (offset) {
            bb->add_inst(RVAdd::create(offset, offset, tmp));
        } else {
            offset = tmp;
        }
    }
    if (!offset) {
        offset = allocate_register();
        bb->add_inst(RVLi::create(offset, RVImmediate::create(0)));
    }
    if (elem_bytes != 1) {
        int shift = 0;
        int t = elem_bytes;
        while ((t & 1) == 0) {
            ++shift;
            t >>= 1;
        }
        if ((1 << shift) == elem_bytes) {
            bb->add_inst(RVSlli::create(offset, offset, RVImmediate::create(shift)));
        } else {
            auto elem_reg = allocate_register();
            bb->add_inst(RVLi::create(elem_reg, RVImmediate::create(elem_bytes)));
            bb->add_inst(RVMul::create(offset, offset, elem_reg));
        }
    }
    bb->add_inst(RVAdd::create(result, base, offset));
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
    // 获取参数
    auto &operands = memset->get_operands_ref();
    // base地址
    auto base = get_operand(bb, operands[0]);
    // val和size直接从memset对象获取
    int val = memset->get_val();
    int size = memset->get_size();

    // a0: 起始地址
    bb->add_inst(RVMv::create(reg_info::get_arg_reg(0), base));
    // a1: 值
    bb->add_inst(RVLi::create(reg_info::get_arg_reg(1), RVImmediate::create(val)));
    // a2: 长度
    bb->add_inst(RVLi::create(reg_info::get_arg_reg(2), RVImmediate::create(size)));

    // 使用RVStackFixer动态适配当前函数的栈帧
    auto *reg_up = reg_info::get_cpu_reg(9); // x9
    bb->add_inst(RVLi::create(reg_up, RVStackFixer::create(current_function, 0)));
    bb->add_inst(RVSub::create(reg_info::get_sp(), reg_info::get_sp(), reg_up));
    // 调用memset
    auto *jal_inst = RVJal::create(reg_info::get_ra(), RVLabel::create("memset"));
    bb->add_inst(jal_inst);
    // 恢复sp
    bb->add_inst(RVAdd::create(reg_info::get_sp(), reg_info::get_sp(), reg_up));
}

void RVTranslator::translate_lib_functions() {
    using ir::Function;
    const auto &lib_funcs = Function::get_lib_funcs();
    std::string parallel_start_name = "@_sysy_starttime";
    std::string parallel_end_name = "@_sysy_stoptime";
    for (const auto &func : lib_funcs) {
        if (!func) continue;
        // logger::INFO(func->get_name());
        // if (func->get_name() == parallel_start_name && Config::parallelOpen) {
        //     auto *parallel_start = rv_module->new_function(parallelStartName.substr(1));
        //     // 可在此调用 buildParallelBegin(parallelStart); // 如需特殊处理
        //     parallel_start->parse_args(func->get_arguments_ref(), value_to_operand, nullptr);
        // } else if (func->get_name() == parallel_end_name && Config::parallelOpen) {
        //     auto *parallel_end = rv_module->new_function(parallelEndName.substr(1));
        //     // 可在此调用 buildParallelEnd(parallelEnd); // 如需特殊处理
        //     parallel_end->parse_args(func->get_arguments_ref(), value_to_operand, nullptr);
        // } else {
        //     auto *rv_func = rv_module->new_function(func->get_name());
        //     rv_func->parse_args(func->get_arguments_ref(), value_to_operand, nullptr);
        // }
        current_function = rv_module->new_function(func->get_name());
        current_function->set_return_vir_reg(allocate_register());
        current_function->translate_args(func->get_arguments_ref(), value_to_operand, nullptr);
    }
}

// 获取指针指向的内容类型（非指针直接返回自身）
static std::shared_ptr<ir::Type> get_pointed_content_type(const std::shared_ptr<ir::Value>& ptr) {
    auto ty = ptr->get_type();
    if (ty && ty->is_pointer_ty()) {
        return std::dynamic_pointer_cast<ir::PointerType>(ty)->get_reference_type();
    }
    return ty;
}

}  // namespace backend::riscv
