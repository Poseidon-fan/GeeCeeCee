#include <memory>

#include "ir/module.hpp"
#include "ir/value.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
void fold_cal_inst(ir::Module *module);
std::shared_ptr<ir::Value> simplify_inst(std::shared_ptr<ir::Instruction> inst);

void ConstFold::run(ir::Module *module) { fold_cal_inst(module); }

void fold_cal_inst(ir::Module *module) {
    module->for_each_func([](auto &&function) {
        function->for_each_block([](auto &&basic_block) {
            auto &instructions = basic_block->get_instructions_ref();
            for (auto it = instructions.begin(); it != instructions.end();) {
                auto inst = *it;
                auto new_val = simplify_inst(inst);
                if (new_val != inst) {
                    it = util::substitute(inst, new_val);
                } else {
                    ++it;
                }
            }
        });
    });
}

std::shared_ptr<ir::Value> simplify_inst(std::shared_ptr<ir::Instruction> inst) {
    // For now, just return the instruction itself (no simplification)
    // This will be implemented later with actual constant folding logic
    return inst;
}

template <ir::Instruction::InstructionType type>
std::shared_ptr<ir::Value> simplify_binary_inst(std::shared_ptr<ir::Instruction> inst) {
    // static_assert(expression, );
}

}  // namespace opt::pass
