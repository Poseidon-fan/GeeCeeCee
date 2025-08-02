#include <memory>

#include "ir/instruction.hpp"
#include "ir/type.hpp"
#include "ir/value.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
static void array_lift(std::shared_ptr<ir::Function> func);

bool LocalArrayLift::run(ir::Module *module) {
    logger::INFO("Running LocalArrayLift...");
    module->for_each_func([](auto &func) {
        if (func->is_main() || func->opt_info.callers.size() == 1) {
            array_lift(func);
        }
    });
    return false;
}

static void array_lift(std::shared_ptr<ir::Function> func) {
    for (auto &block : func->get_basic_blocks_ref()) {
        for (auto inst : block->get_instructions()) {
            auto alloca = std::dynamic_pointer_cast<ir::Alloca>(inst);
            if (!alloca) continue;
            if (auto loop = alloca->get_parent_block().lock()->opt_info.loop.lock(); loop && loop->depth != 0) continue;

            auto array_type = std::dynamic_pointer_cast<ir::ArrayType>(
                std::dynamic_pointer_cast<ir::PointerType>(alloca->get_type())->get_reference_type());
            if (!array_type) continue;

            // TODO(Xingkun): Is it useful? LLVM does not do this.
        }
    }
}
}  // namespace opt::pass
