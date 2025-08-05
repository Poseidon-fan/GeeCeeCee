#include <memory>
#include <unordered_map>

#include "ir/support.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"

// NOTE: only peephole inside basic block, consider enhancing it by dom analysis

namespace opt::pass {
static bool modified = false;
static ir::opt_support::PointerBaseInfo *ptr_base_info;
// record each ptr's cur val
static std::unordered_map<std::shared_ptr<ir::Value>, std::shared_ptr<ir::Value>> ptr_value_map;

static void reduce_loads(std::shared_ptr<ir::BasicBlock> block);

bool LoadElimination::run(ir::Module *module) {
    logger::INFO("Running LoadElimination...");
    modified = false;
    ptr_base_info = &module->opt_info.pointer_base_info;
    module->for_each_func([](auto &func) { func->for_each_block([](auto &block) { reduce_loads(block); }); });
    return modified;
}

static void reduce_loads(std::shared_ptr<ir::BasicBlock> block) {
    for (const auto &inst : block->get_instructions()) {
        if (auto load = std::dynamic_pointer_cast<ir::Load>(inst)) {
            auto ptr = ptr_base_info->query(load->addr());
            if (!ptr) continue;
            if (ptr_value_map.count(*ptr)) {
                modified = true;
                util::substitute(load, ptr_value_map.at(*ptr));
            } else
                ptr_value_map[*ptr] = load;
        } else if (auto store = std::dynamic_pointer_cast<ir::Store>(inst)) {
            auto ptr = ptr_base_info->query(store->addr());
            if (!ptr) continue;
            // TODO(Xingkun): if last value is store and never used, remove it
            ptr_value_map[*ptr] = store->val();
        } else if (auto call = std::dynamic_pointer_cast<ir::Call>(inst)) {
            // TODO(Xingkun): enhance it by side effect analysis, cross function
            ptr_value_map.clear();
        }
    }

    ptr_value_map.clear();
}

}  // namespace opt::pass
