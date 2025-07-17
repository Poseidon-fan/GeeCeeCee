#include <memory>
#include <optional>
#include <queue>

#include "ir/instruction.hpp"
#include "ir/value.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
static bool judge_pure_inside(std::shared_ptr<ir::Function> func);
static std::optional<std::shared_ptr<ir::Store>> store2alloca(std::shared_ptr<ir::Store> store);
static std::optional<std::shared_ptr<ir::Alloca>> load2alloca(std::shared_ptr<ir::Load> load);

static std::queue<std::shared_ptr<ir::Function>> worklist;

void PureFunctionAnalysis::run(ir::Module *module) {
    module->for_each_func([](auto &func) {
        func->is_pure = false;
        func->effected_global_vars.clear();
    });
    module->for_each_func([&](auto &func) {
        func->is_pure = judge_pure_inside(func);
        if (!func->is_pure || func->effected_global_vars.empty()) worklist.push(func);
        // TODO(Xingkun) Propagation
    });
}

static bool judge_pure_inside(std::shared_ptr<ir::Function> func) {
    func->for_each_block([&](auto &block) {
        block->for_each_instruction([&](auto &inst) {
            if (auto store = std::dynamic_pointer_cast<ir::Store>(inst); store && store2alloca(store) == std::nullopt) {
                if (auto global_var = std::dynamic_pointer_cast<ir::GlobalVariable>(store->addr())) {
                    func->effected_global_vars.insert(global_var);
                }
                return false;
            } else if (auto load = std::dynamic_pointer_cast<ir::Load>(inst);
                       load && load2alloca(load) == std::nullopt) {
                if (auto global_var = std::dynamic_pointer_cast<ir::GlobalVariable>(load->addr())) {
                    func->effected_global_vars.insert(global_var);
                }
                return false;
            }
        });
    });
    return true;
}
/**
 * Attempt to restore store to lvalue (alloca instruction)
 * Used to determine if there are side effects
 */
static std::optional<std::shared_ptr<ir::Store>> store2alloca(std::shared_ptr<ir::Store> store) {
    // If lval cannot be converted to alloca instruction, it means it's non-local and has side effects
    auto lval = store->addr();
    while (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(lval)) lval = gep->base_ptr();
    if (auto alloca = std::dynamic_pointer_cast<ir::Alloca>(lval)) return store;
    return std::nullopt;
}

static std::optional<std::shared_ptr<ir::Alloca>> load2alloca(std::shared_ptr<ir::Load> load) {
    // If lval cannot be converted to alloca instruction, it means it's non-local and has side effects
    auto lval = load->addr();
    while (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(lval)) lval = gep->base_ptr();
    if (auto alloca = std::dynamic_pointer_cast<ir::Alloca>(lval)) return alloca;
    return std::nullopt;
}
}  // namespace opt::pass
