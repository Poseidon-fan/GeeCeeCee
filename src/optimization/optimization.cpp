#include "optimization.h"

#include "ir/instruction.hpp"
#include "log.hpp"
namespace optimization {
void RemoveUnreachableInstructions::run(ir::Module *module) const {
    logger::INFO("RemoveUnreachableInstructions::run");

    for (const auto &func : module->get_functions_ref()) {
        for (const auto &basic_block : func->get_basic_blocks_ref()) {
            bool reachable = true;
            auto &instructions = basic_block->get_instructions_ref();
            for (auto it = instructions.begin(); it != instructions.end();) {
                if (!reachable) {
                    it = instructions.erase(it);
                } else {
                    if ((*it)->get_ins_type() == ir::Instruction::InstructionType::BR ||
                        (*it)->get_ins_type() == ir::Instruction::InstructionType::RET) {
                        reachable = false;
                    }
                    ++it;
                }
            }
        }
    }
}

void ControlFlowGraphAnalyzation::run(ir::Module *module) const {
    logger::INFO("ControlFlowGraphAnalyzation::run");

    for (const auto &func : module->get_functions_ref()) {
        std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>>
            predecessor_map;
        std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>> successor_map;

        for (const auto &basic_block : func->get_basic_blocks_ref()) {
        }
    }
}

void RemoveUnreachableBasicBlocks::run(ir::Module *module) const {
    logger::INFO("RemoveUnreachableBasicBlocks::run");

    for (const auto &func : module->get_functions_ref()) {
        // create a map to check if basic blocks are reachable
        std::unordered_map<std::shared_ptr<ir::BasicBlock>, bool> reachable_map;
        for (const auto &basic_block : func->get_basic_blocks_ref()) {
            reachable_map.emplace(basic_block, false);
        }
        check_reachable(func->get_basic_blocks_ref().front(), reachable_map);

        // remove unreachable basic blocks
        std::vector<std::shared_ptr<ir::BasicBlock>> to_remove;
        for (const auto &p : reachable_map) {
            if (!p.second) {
                to_remove.push_back(p.first);
            }
        }
        for (const auto &basic_block : to_remove) {
            basic_block->remove_self();
        }
    }
}

void RemoveUnreachableBasicBlocks::check_reachable(
    const std::shared_ptr<ir::BasicBlock> &basic_block,
    std::unordered_map<std::shared_ptr<ir::BasicBlock>, bool> &reachable_map) {
    // if is already reachable, return
    if (reachable_map[basic_block]) {
        return;
    }

    // set reachable
    reachable_map[basic_block] = true;

    // check successors
    for (const std::weak_ptr<ir::BasicBlock> &weak_suc : basic_block->get_successors_ref()) {
        if (std::shared_ptr<ir::BasicBlock> suc = weak_suc.lock()) {
            check_reachable(suc, reachable_map);
        }
    }
}

void Mem2Reg::run(ir::Module *module) const {
    logger::INFO("Mem2Reg::run");

    for (const auto &func : module->get_functions_ref()) {
        auto &basic_blocks = func->get_basic_blocks_ref();
    }
}
}  // namespace optimization
