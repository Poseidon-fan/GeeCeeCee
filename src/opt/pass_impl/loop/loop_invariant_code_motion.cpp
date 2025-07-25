#include <memory>
#include <unordered_set>

#include "ir/instruction.hpp"
#include "ir/module.hpp"
#include "ir/support.hpp"
#include "ir/value.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
static ir::opt_support::AliasInfo *alias_info;

static std::unordered_set<std::shared_ptr<ir::Load>> loads;
static std::unordered_set<std::shared_ptr<ir::Store>> stores;
static std::unordered_set<std::shared_ptr<ir::Instruction>> after;
static std::unordered_set<std::shared_ptr<ir::Instruction>> before;
static std::unordered_set<std::shared_ptr<ir::Value>> changed_pointers;
static std::unordered_set<std::shared_ptr<ir::Value>> used_pointers;

static bool move_on_loop(std::shared_ptr<ir::opt_support::LoopInfo> loop);

void LoopInvariantCodeMotion::run(ir::Module *module) {
    alias_info = &module->opt_info.alias_info;
    for (auto &func : module->get_functions_ref()) {
        for (const auto &loop : func->opt_info.loop_forest) {
            while (true)
                if (!move_on_loop(loop)) break;
        }
    }
}

static bool move_on_loop(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    bool modified = false;
    loads.clear();
    stores.clear();
    after.clear();
    before.clear();
    changed_pointers.clear();
    used_pointers.clear();

    // traverse all blocks in the loop, collect loads and stores
    auto all_blocks = loop->all_blocks();
    for (const auto &block : all_blocks) {
        for (const auto &inst : block->get_instructions_ref()) {
            if (auto call = std::dynamic_pointer_cast<ir::Call>(inst)) {
                // loop has side effect call, operate conservatively
                auto callee = call->get_function();
                if (callee->opt_info.has_side_effect) return false;
            } else if (auto store = std::dynamic_pointer_cast<ir::Store>(inst)) {
                stores.insert(store);
                changed_pointers.insert(store->addr());
            } else if (auto load = std::dynamic_pointer_cast<ir::Load>(inst)) {
                loads.insert(load);
                used_pointers.insert(load->addr());
            }
        }
    }

    for (auto &store : stores) {
        if (auto i = std::dynamic_pointer_cast<ir::Instruction>(store->addr());
            i && all_blocks.count(i->get_parent_block().lock()))
            continue;
        // TODO
    }
}
}  // namespace opt::pass
