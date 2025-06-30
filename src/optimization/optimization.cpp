#include "optimization.h"

#include <algorithm>
#include <vector>

#include "ir/instruction.hpp"
#include "log.hpp"
#include "util.hpp"
namespace optimization {
void RemoveUnreachableInstructions::run(ir::Module *module) const {
    logger::INFO("RemoveUnreachableInstructions::run");

    for (const auto &func : module->get_functions_ref()) {
        for (const auto &basic_block : func->get_basic_blocks_ref()) {
            bool reachable = true;
            auto &instructions = basic_block->get_instructions_ref();
            for (auto it = instructions.begin(); it != instructions.end();) {
                if (!reachable) {
                    // TODO: remove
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
            auto &br = basic_block->get_instructions_ref().back();

            if (br->get_ins_type() != ir::Instruction::InstructionType::BR) {
                continue;
            }
            const auto br_ins = std::dynamic_pointer_cast<ir::Br>(br);

            // conditional br
            if (br->get_operands_ref().size() > 1) {
                if (auto if_basic_block = std::dynamic_pointer_cast<ir::BasicBlock>(br_ins->get_operands_ref().at(1))) {
                    successor_map[basic_block].push_back(if_basic_block);
                    predecessor_map[if_basic_block].push_back(basic_block);
                }
                if (auto else_basic_block =
                        std::dynamic_pointer_cast<ir::BasicBlock>(br_ins->get_operands_ref().at(2))) {
                    successor_map[basic_block].push_back(else_basic_block);
                    predecessor_map[else_basic_block].push_back(basic_block);
                }
            }
            // unconditional br
            else if (br->get_operands_ref().size() == 1) {
                auto target = br_ins->get_operands_ref().front();
                if (auto target_basic_block = std::dynamic_pointer_cast<ir::BasicBlock>(target)) {
                    successor_map[basic_block].push_back(target_basic_block);
                    predecessor_map[target_basic_block].push_back(basic_block);
                }
            } else {
                __builtin_unreachable();
            }
        }

        // set predecessors and successors
        for (const auto &basic_block : func->get_basic_blocks_ref()) {
            basic_block->set_successors(to_weak_vector(successor_map[basic_block]));
        TODO:
            basic_block->set_predecessors(to_weak_vector(predecessor_map[basic_block]));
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

        // check reachability
        check_reachable(func->get_basic_blocks_ref().front(), reachable_map);

        // remove unreachable basic blocks
        std::vector<std::shared_ptr<ir::BasicBlock>> to_remove;
        for (const auto &p : reachable_map) {
            if (!p.second) {
                p.first->remove_self();
            }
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
    for (const std::weak_ptr<ir::BasicBlock> &weak_successor : basic_block->get_successors_ref()) {
        if (std::shared_ptr<ir::BasicBlock> suc = weak_successor.lock()) {
            check_reachable(suc, reachable_map);
        }
    }
}

void DominanceAnalyzation::run(ir::Module *module) const {
    logger::INFO("DominanceAnalyzation::run");

    for (const auto &func : module->get_functions_ref()) {
        build_dominance(func);
        build_immediate_dominance(func);
        // build_dominance_frontier(func);
    }
}

void DominanceAnalyzation::build_dominance(std::shared_ptr<ir::Function> func) {
    for (auto &dominator : func->get_basic_blocks_ref()) {
        std::vector<std::shared_ptr<ir::BasicBlock>> reachable;
        build_reachable(reachable, func->get_basic_blocks().at(0), dominator);

        // dominated = all - reachable
        std::vector<std::shared_ptr<ir::BasicBlock>> dominated;
        for (const auto &bb : func->get_basic_blocks_ref()) {
            if (std::find(reachable.begin(), reachable.end(), bb) == reachable.end()) {
                dominated.push_back(bb);
            }
        }

        dominator->set_dominated(to_weak_vector(dominated));
    }
}

void DominanceAnalyzation::build_immediate_dominance(std::shared_ptr<ir::Function> func) {
    std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::shared_ptr<ir::BasicBlock>> immediate_dominator_map;
    std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>>
        immediate_dominated_map;

    for (const auto &dominator : func->get_basic_blocks_ref()) {
        for (const auto &weak_dominated : dominator->get_dominated_ref()) {
            if (std::shared_ptr<ir::BasicBlock> dominated = weak_dominated.lock()) {
            }
        }
    }

    for (const auto &basic_block : func->get_basic_blocks_ref()) {
        basic_block->set_immediate_dominator(immediate_dominator_map[basic_block]);
        basic_block->set_immediate_dominated(to_weak_vector(immediate_dominated_map[basic_block]));
    }
}

void DominanceAnalyzation::build_reachable(std::vector<std::shared_ptr<ir::BasicBlock>> &reachable,
                                           const std::shared_ptr<ir::BasicBlock> &root,
                                           const std::shared_ptr<ir::BasicBlock> &dominator) {
    if (root == dominator) {
        return;
    }
    reachable.push_back(root);

    // dfs
    for (const std::weak_ptr<ir::BasicBlock> &weak_successor : root->get_successors_ref()) {
        if (std::shared_ptr<ir::BasicBlock> successor = weak_successor.lock()) {
            if (std::find(reachable.begin(), reachable.end(), successor) == reachable.end()) {
                build_reachable(reachable, successor, dominator);
            }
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
