#include "opt/pass.hpp"

namespace opt::pass {
void CallGraphAnalyzation::run(ir::Module *module) {
    module->for_each_func([](auto &func) {
        func->opt_info.callees.clear();
        func->opt_info.callers.clear();
    });
    module->for_each_func([](auto &caller) {
        caller->for_each_block([&](auto &block) {
            block->for_each_instruction([&](auto &inst) {
                if (inst->is_type(ir::Instruction::InstructionType::CALL)) {
                    auto callee = std::dynamic_pointer_cast<ir::Call>(inst)->get_function();
                    callee->opt_info.callers.insert(caller);
                    caller->opt_info.callees.insert(callee);
                    if (caller == callee) caller->opt_info.is_recursive = true;
                }
            });
        });
    });
}
}  // namespace opt::pass
