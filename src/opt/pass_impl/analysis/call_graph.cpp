#include "opt/pass.hpp"

namespace opt::pass {
void CallGraphAnalyzation::run(ir::Module *module) {
    module->for_each_func([](auto &func) {
        func->callees.clear();
        func->callers.clear();
    });
    module->for_each_func([](auto &caller) {
        caller->for_each_block([&](auto &block) {
            block->for_each_instruction([&](auto &inst) {
                if (inst->is_type(ir::Instruction::InstructionType::CALL)) {
                    auto callee = std::dynamic_pointer_cast<ir::Call>(inst)->get_function();
                    if (ir::Function::is_lib(callee)) return;
                    callee->callers.insert(caller);
                    caller->callees.insert(callee);
                }
            });
        });
    });
}
}  // namespace opt::pass
