#include <memory>
#include <optional>
#include <unordered_map>

#include "ir/support.hpp"
#include "ir/value.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"

// NOTE: only peephole inside basic block and scalar, consider enhancing it by dom analysis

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
    for (auto &inst : block->get_instructions()) {
        if (auto load = std::dynamic_pointer_cast<ir::Load>(inst)) {
            auto addr = load->addr();
            if (!std::dynamic_pointer_cast<ir::GlobalVariable>(addr)) continue;
            if (ptr_value_map.count(addr)) {
                modified = true;
                util::substitute(load, ptr_value_map.at(addr));
            } else {
                ptr_value_map[addr] = load;
            }
        } else if (auto store = std::dynamic_pointer_cast<ir::Store>(inst)) {
            auto addr = store->addr();
            if (!std::dynamic_pointer_cast<ir::GlobalVariable>(addr)) continue;
            ptr_value_map[addr] = store->val();
        }
    }

    ptr_value_map.clear();
}

}  // namespace opt::pass
