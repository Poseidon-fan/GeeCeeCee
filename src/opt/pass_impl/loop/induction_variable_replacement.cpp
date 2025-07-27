#include <memory>

#include "ir/instruction.hpp"
#include "ir/support.hpp"
#include "ir/value.hpp"
#include "opt/pass.hpp"

namespace opt::pass {

static ir::opt_support::SCEVInfo *scev_info;

static void execute(std::shared_ptr<ir::opt_support::LoopInfo> loop);

void InductionVariableReplacement::run(ir::Module *module) {
    scev_info = &module->opt_info.scev_info;
    for (auto &func : module->get_functions_ref()) {
        for (const auto &loop : func->opt_info.loop_forest) {
            execute(loop);
        }
    }
}

static void execute(std::shared_ptr<ir::opt_support::LoopInfo> loop) {}

static bool could_cal_trip_count(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    // if (loop->trip_count.has_value()) return true;
    auto tail_br = std::dynamic_pointer_cast<ir::Br>(loop->header->tail_instruction());
    if (!tail_br || !tail_br->is_cond_branch()) return false;
    auto cond = tail_br->get_operands_ref()[0];
    auto icmp = std::dynamic_pointer_cast<ir::ICmp>(cond);
    if (!icmp) return false;

    auto op1 = icmp->get_operands_ref()[0];
    auto op2 = icmp->get_operands_ref()[1];
    if (std::dynamic_pointer_cast<ir::Phi>(op1) && std::dynamic_pointer_cast<ir::ConstantInt>(op2)) {
        auto phi = std::dynamic_pointer_cast<ir::Phi>(op1);
        auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(op2);
        if (!scev_info->contains(phi)) return false;
        if (loop->exits.size() > 1) return false;

        int n = const_int->get_val();
    }
}

}  // namespace opt::pass
