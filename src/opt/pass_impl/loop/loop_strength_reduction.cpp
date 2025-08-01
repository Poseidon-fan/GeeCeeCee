// TODO(Xingkun): use SCEV to do this, instead of ind_var_info
#include <memory>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/support.hpp"
#include "ir/type.hpp"
#include "ir/value.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {
static bool modified = false;
// mul -> [mul_int, ind_var_info]
static std::unordered_map<std::shared_ptr<ir::Mul>,
                          std::pair<std::shared_ptr<ir::ConstantInt>, ir::opt_support::IndVarInfo>>
    mul_replace_map;

static void collect(std::shared_ptr<ir::opt_support::LoopInfo> loop);
static void reduct(std::shared_ptr<ir::Mul> mul,
                   std::shared_ptr<ir::ConstantInt> mul_int,
                   ir::opt_support::IndVarInfo ind_var_info);

bool LoopStrengthReduction::run(ir::Module *module) {
    logger::INFO("Running LoopStrengthReduction...");
    modified = false;
    mul_replace_map.clear();
    for (auto &func : module->get_functions_ref()) {
        for (const auto &loop : func->opt_info.loop_forest) {
            collect(loop);
        }
    }
    modified = !mul_replace_map.empty();
    for (auto &[mul, tmp] : mul_replace_map) {
        auto [mul_int, ind_var_info] = tmp;
        reduct(mul, mul_int, std::move(ind_var_info));
    }
    return modified;
}

static void collect(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    if (loop->ind_vars.empty()) return;
    for (auto &block : loop->blocks) {
        for (auto &inst : block->get_instructions_ref()) {
            auto mul = std::dynamic_pointer_cast<ir::Mul>(inst);
            if (!mul) continue;
            auto match_res = util::match_binary_operands<ir::Value, ir::ConstantInt>(mul);
            if (!match_res) continue;
            auto match_pair = match_res.value();
            auto var = match_pair.first;
            auto const_int = match_pair.second;
            auto it = std::find_if(
                loop->ind_vars.begin(), loop->ind_vars.end(), [&var](auto &info) { return info.ind_var == var; });
            if (it == loop->ind_vars.end()) continue;
            auto ind_var_info = *it;
            if (!std::dynamic_pointer_cast<ir::ConstantInt>(ind_var_info.step)) continue;
            if (!std::dynamic_pointer_cast<ir::Add>(ind_var_info.alu)) continue;
            if (!std::dynamic_pointer_cast<ir::Phi>(ind_var_info.ind_var)) continue;
            mul_replace_map[mul] = {const_int, ind_var_info};
        }
    }
}

static void reduct(std::shared_ptr<ir::Mul> mul,
                   std::shared_ptr<ir::ConstantInt> mul_int,
                   ir::opt_support::IndVarInfo ori_ind_var_info) {
    // 1. construct new ind_var
    auto ori_ind_var = std::dynamic_pointer_cast<ir::Phi>(ori_ind_var_info.ind_var);
    auto new_ind_var = ir::Phi::create(ori_ind_var->get_parent_block().lock(),
                                       {ori_ind_var_info.init},
                                       {util::get_phi_block(ori_ind_var, ori_ind_var_info.init)},
                                       ori_ind_var->get_type(),
                                       gen_local_var_name());
    ori_ind_var->get_parent_block().lock()->add_instruction(ori_ind_var->node++, new_ind_var);

    // 2. calculate the new step
    auto new_step = std::make_shared<ir::ConstantInt>(
        ir::IntegerType::get(32),
        std::dynamic_pointer_cast<ir::ConstantInt>(ori_ind_var_info.step)->get_val() * mul_int->get_val());

    // 3. construct new add inst
    auto ori_add = std::dynamic_pointer_cast<ir::Add>(ori_ind_var_info.alu);
    auto new_add = ir::Add::create(ori_add->get_parent_block().lock(), new_ind_var, new_step, gen_local_var_name());
    ori_add->get_parent_block().lock()->add_instruction(ori_add->node++, new_add);

    // 4. add incoming
    util::add_incoming(new_ind_var, new_add->get_parent_block().lock(), new_add);

    // 5. substitute mul with new_ind_var
    util::substitute(mul, new_ind_var);

    // TODO(Xingkun): 6. maintain ind_var_info
}

}  // namespace opt::pass
