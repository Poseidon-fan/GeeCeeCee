// It's hard to source an array ptr, only consider scalar here.

#include <iostream>
#include <memory>
#include <stack>
#include <unordered_map>
#include <unordered_set>

#include "ir/instruction.hpp"
#include "ir/type.hpp"
#include "ir/value.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
// record the address value each func stores
static std::unordered_map<std::shared_ptr<ir::Function>, std::unordered_set<std::shared_ptr<ir::Value>>> func_stores;

// map the address ptr (GlobalVariable | Alloca) to its current value (Store)
static std::stack<std::unordered_map<std::shared_ptr<ir::Value>, std::shared_ptr<ir::Value>>> address_map;

static void collect_func_stores(ir::Module *module);
static std::shared_ptr<ir::Value> search_ptr_root(std::shared_ptr<ir::Value> ptr);
static void reduce_stores(std::shared_ptr<ir::Function> func);

bool LoadReduce::run(ir::Module *module) {
    logger::INFO("Running LoadReduce...");
    func_stores.clear();
    auto functions = module->get_functions_ref();
    auto main_func =
        *std::find_if(functions.begin(), functions.end(), [](const auto &func) { return func->is_main(); });
    collect_func_stores(module);
    module->for_each_func([](auto &func) { reduce_stores(func); });
    return false;
}

static void collect_func_stores(ir::Module *module) {
    // TODO(Xingkun): time consuming optimize -- `Store` rel could be calculated once, and use `CallGraphAnalyzation`
    // instead of traverse all funcs
    while (true) {
        bool modified = false;
        module->for_each_func([&](auto &func) {
            func->for_each_block([&](auto &block) {
                block->for_each_instruction([&](auto &inst) {
                    if (auto store = std::dynamic_pointer_cast<ir::Store>(inst)) {
                        auto root_ptr = search_ptr_root(store->addr());
                        // exclude array value
                        if (std::dynamic_pointer_cast<ir::PointerType>(root_ptr->get_type())->is_array_ty()) return;
                        if (func_stores[func].insert(root_ptr).second) modified = true;
                    } else if (auto atomic_add = std::dynamic_pointer_cast<ir::AtomicAdd>(inst)) {
                        auto root_ptr = search_ptr_root(atomic_add->get_ptr());
                        // exclude array value
                        if (std::dynamic_pointer_cast<ir::PointerType>(root_ptr->get_type())->is_array_ty()) return;
                        if (func_stores[func].insert(root_ptr).second) modified = true;
                    } else if (auto call = std::dynamic_pointer_cast<ir::Call>(inst)) {
                        auto callee = std::dynamic_pointer_cast<ir::Function>(call->get_operands_ref()[0]);
                        for (auto &addr : func_stores[callee]) {
                            // exlucde local value in another func
                            if (auto global_var = std::dynamic_pointer_cast<ir::GlobalVariable>(addr)) {
                                if (func_stores[func].insert(global_var).second) modified = true;
                            }
                        }
                    }
                });
            });
        });

        if (!modified) break;
    }
}

static std::shared_ptr<ir::Value> search_ptr_root(std::shared_ptr<ir::Value> ptr) {
    for (auto root = ptr;;) {
        if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(root))
            root = gep->base_ptr();
        else if (auto load = std::dynamic_pointer_cast<ir::Load>(root))
            root = load->addr();
        else
            return root;
    }
}

static void reduce_stores(std::shared_ptr<ir::Function> func) {}
}  // namespace opt::pass
