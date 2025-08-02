#include <memory>

#include "ir/value.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
static bool modified = false;

static void try_merge(std::shared_ptr<ir::Function> func);

bool BlockMerge::run(ir::Module *module) {
    logger::INFO("Running BlockMerge...");
    modified = false;
    module->for_each_func([](auto &func) { try_merge(func); });
    return modified;
}

static void try_merge(std::shared_ptr<ir::Function> func) {
    for (auto block : func->get_basic_blocks()) {
        if (block->opt_info.successors.size() != 1) continue;
        auto tail_br = std::dynamic_pointer_cast<ir::Br>(block->tail_instruction());
        if (!tail_br || tail_br->is_cond_branch()) continue;
        auto to = std::dynamic_pointer_cast<ir::BasicBlock>(tail_br->get_operands_ref()[0]);
        if (!to || to->opt_info.predecessors.size() != 1) continue;
        assert(to->opt_info.predecessors.front().lock() == block);
        modified = true;

        // clear phi
        for (const auto &phi : util::get_phis(to)) {
            auto value = phi->get_operands_ref()[0];
            util::substitute(phi, value);
        }

        // remove br
        util::remove_instruction(tail_br);
        to->opt_info.remove_predecessor(block);

        // move instructions to successor
        auto instructions = block->get_instructions();
        for (auto it = instructions.rbegin(); it != instructions.rend(); it++) {
            auto inst = *it;
            inst->set_parent_block(to);
            block->get_instructions_ref().erase(inst->node);
            to->add_instruction(to->get_instructions_ref().begin(), inst);
        }

        // redirect predecessors
        auto preds = block->opt_info.predecessors;
        for (auto &weak_pred : preds) {
            util::redirect(weak_pred.lock(), block, to);
        }

        // remove block
        util::remove_basic_block(block);
    }
}
}  // namespace opt::pass
