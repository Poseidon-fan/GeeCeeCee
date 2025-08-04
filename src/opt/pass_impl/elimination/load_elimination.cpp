#include <memory>
#include <optional>
#include <unordered_map>

#include "ir/support.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"

// NOTE: only peephole inside basic block, consider enhancing it by dom analysis

namespace opt::pass {
static bool modified = false;

static std::unordered_map<std::shared_ptr<ir::Value>, std::shared_ptr<ir::Value>> ptr_value_map;

static void reduce_loads(std::shared_ptr<ir::BasicBlock> block);

bool LoadElimination::run(ir::Module *module) {
    logger::INFO("Running LoadElimination...");
    modified = false;
    module->for_each_func([](auto &func) { func->for_each_block([](auto &block) { reduce_loads(block); }); });
    return modified;
}

static void reduce_loads(std::shared_ptr<ir::BasicBlock> block) {
    for (const auto &inst : block->get_instructions()) {
        if (auto load = std::dynamic_pointer_cast<ir::Load>(inst)) {
            auto addr = load->addr();
            if (ptr_value_map.count(addr)) {
                modified = true;
                util::substitute(load, ptr_value_map.at(addr));
            } else {
                ptr_value_map[addr] = load;
            }
        } else if (auto store = std::dynamic_pointer_cast<ir::Store>(inst)) {
            auto addr = store->addr();
            auto val = store->val();
            ptr_value_map[addr] = val;
            // TODO(Xingkun): eliminate store if nerver used
        } else if (auto call = std::dynamic_pointer_cast<ir::Call>(inst)) {
            auto func = call->get_function();
            if (!func->opt_info.has_global_memory_read || !func->opt_info.has_global_memory_write)
                ptr_value_map.clear();
        }
    }

    ptr_value_map.clear();
}

}  // namespace opt::pass
