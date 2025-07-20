#include <iostream>

#include "opt/pass.hpp"

namespace opt::pass {

void LoopSimplification::run(ir::Module *module) {
    module->for_each_func([](auto &func) {
        for (const auto &loop : func->opt_info.loop_forest) {
            // std::cout << "\n\n\nloop: " << std::endl;
            // std::cout << "depth: " << loop->depth << std::endl;
            // std::cout << "header: " << loop->header->get_name() << std::endl;
            // for (auto &block : loop->blocks) {
            //     std::cout << "block: " << block->get_name() << std::endl;
            // }
            // std::cout << "\n";
            // for (auto &latch : loop->latches) {
            //     std::cout << "latch: " << latch->get_name() << std::endl;
            // }
            // std::cout << "\n";
            // for (auto &exit : loop->exits) {
            //     std::cout << "exit: " << exit->get_name() << std::endl;
            // }
            // std::cout << "\n";
            // for (auto &exit : loop->exitings) {
            //     std::cout << "exiting: " << exit->get_name() << std::endl;
            // }
            // std::cout << "\n";
        }
    });
}

}  // namespace opt::pass
