#include <memory>

#include "ir/value.hpp"
#include "log.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
static void analyze_ind_var(std::shared_ptr<ir::opt_support::LoopInfo> loop);

void InductionVariableAnalyzation::run(ir::Module *module) {
    for (auto &func : module->get_functions_ref()) {
        for (const auto &loop : func->opt_info.loop_forest) {
            analyze_ind_var(loop);
        }
    }
}

static ir::opt_support::IndVarInfo::CondType get_cond_type(std::shared_ptr<ir::ICmp> icmp) {
    switch (icmp->get_cmp_type()) {
        case ir::ICmp::ICmpType::SLT:
            return ir::opt_support::IndVarInfo::CondType::LT;
        case ir::ICmp::ICmpType::SLE:
            return ir::opt_support::IndVarInfo::CondType::LE;
        case ir::ICmp::ICmpType::SGT:
            return ir::opt_support::IndVarInfo::CondType::GT;
        case ir::ICmp::ICmpType::SGE:
            return ir::opt_support::IndVarInfo::CondType::GE;
        case ir::ICmp::ICmpType::EQ:
            return ir::opt_support::IndVarInfo::CondType::EQ;
        case ir::ICmp::ICmpType::NE:
            return ir::opt_support::IndVarInfo::CondType::NE;
        default:
            logger::WARN("[InductionVariableAnalyzation::get_cond_type] icmp's cmp type is not a valid type");
            __builtin_unreachable();
    }
}

static void analyze_ind_var(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    if (loop->header->opt_info.predecessors.size() != 2 || loop->latches.size() != 1 || loop->exits.size() != 1) {
        logger::WARN("[InductionVariableAnalyzation::analyze_ind_var] loop is not in simplified form");
        loop->ind_var_info = std::nullopt;
        return;
    }
    auto tail_br = std::dynamic_pointer_cast<ir::Br>(loop->header->tail_instruction());
    if (!tail_br || !tail_br->is_cond_branch()) {
        logger::WARN(
            "[InductionVariableAnalyzation::analyze_ind_var] loop header's tail instruction is not a conditional "
            "branch");
        loop->ind_var_info = std::nullopt;
        return;
    }
    auto icmp = std::dynamic_pointer_cast<ir::ICmp>(tail_br->get_operands_ref()[0]);
    if (!icmp) {
        logger::WARN(
            "[InductionVariableAnalyzation::analyze_ind_var] loop header's tail instruction's condition is not a icmp");
        loop->ind_var_info = std::nullopt;
        return;
    }

    std::shared_ptr<ir::Phi> ind_var;
    std::shared_ptr<ir::Value> init, bound, alu;
    if (std::dynamic_pointer_cast<ir::Phi>(icmp->get_operands_ref()[0])) {
        ind_var = std::dynamic_pointer_cast<ir::Phi>(icmp->get_operands_ref()[0]);
        bound = icmp->get_operands_ref()[1];
    } else if (std::dynamic_pointer_cast<ir::Phi>(icmp->get_operands_ref()[1])) {
        ind_var = std::dynamic_pointer_cast<ir::Phi>(icmp->get_operands_ref()[1]);
        bound = icmp->get_operands_ref()[0];
    } else {
        logger::WARN(
            "[InductionVariableAnalyzation::analyze_ind_var] loop header's tail instruction's condition is not a phi");
        loop->ind_var_info = std::nullopt;
        return;
    }
    if (ind_var->get_parent_block().lock() != loop->header) return;

    auto latch = loop->latch();
    for (auto &prec : loop->header->opt_info.predecessors) {
        if (prec.lock() == latch) {
            if (ind_var->get_operands_ref()[1] == prec.lock()) {
                alu = ind_var->get_operands_ref()[0];
                init = ind_var->get_operands_ref()[2];
            } else {
                alu = ind_var->get_operands_ref()[2];
                init = ind_var->get_operands_ref()[0];
            }
        }
    }
    if (!alu || !init) {
        logger::WARN("[InductionVariableAnalyzation::analyze_ind_var] analyze alu and init failed");
        loop->ind_var_info = std::nullopt;
        return;
    }
    auto alu_inst = std::dynamic_pointer_cast<ir::Instruction>(alu);
    if (!alu_inst || !alu_inst->is_binary()) {
        logger::WARN("[InductionVariableAnalyzation::analyze_ind_var] alu is not a binary instruction");
        loop->ind_var_info = std::nullopt;
        return;
    }
    auto step =
        alu_inst->get_operands_ref()[0] == ind_var ? alu_inst->get_operands_ref()[1] : alu_inst->get_operands_ref()[0];
    if (alu_inst->get_ins_type() == ir::Instruction::InstructionType::ADD ||
        alu_inst->get_ins_type() == ir::Instruction::InstructionType::SUB ||
        alu_inst->get_ins_type() == ir::Instruction::InstructionType::MUL) {
        // std::cout << "ind_var: " << ind_var->get_name() << std::endl;
        // std::cout << "init: " << init->get_name() << std::endl;
        // std::cout << "bound: " << bound->get_name() << std::endl;
        // std::cout << "alu: " << alu->get_name() << std::endl;
        // std::cout << "type: " << get_cond_type(icmp) << std::endl;
        // std::cout << "step: " << step->get_name() << std::endl;
        loop->ind_var_info = {ind_var, init, bound, alu, get_cond_type(icmp), step};
    } else {
        loop->ind_var_info = std::nullopt;
    }
}

}  // namespace opt::pass
