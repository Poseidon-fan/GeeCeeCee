#include "pass.hpp"

#include <algorithm>
#include <deque>
#include <vector>

#include "ir/instruction.hpp"
#include "log.hpp"
#include "opt_util.hpp"
#include "util.hpp"

namespace opt::pass {
void RemoveUnreachableInstructions::run(ir::Module *module) {
    logger::INFO("RemoveUnreachableInstructions::run");

    module->for_each_func([&](const auto &func) {
        func->for_each_block([&](const auto &basic_block) {
            bool reachable = true;
            std::vector<std::shared_ptr<ir::Instruction>> instructions_to_remove;

            basic_block->for_each_instruction([&](const auto &ins) {
                if (!reachable) {
                    instructions_to_remove.push_back(ins);
                    return;
                }
                if (ins->get_ins_type() == ir::Instruction::InstructionType::BR ||
                    ins->get_ins_type() == ir::Instruction::InstructionType::RET) {
                    reachable = false;
                }
            });

            for (const auto &ins : instructions_to_remove) {
                util::remove_instruction(ins);
            }
        });
    });
}

void ControlFlowGraphAnalyzation::run(ir::Module *module) {
    logger::INFO("ControlFlowGraphAnalyzation::run");

    module->for_each_func([&](const auto &func) {
        std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>>
            predecessor_map;
        std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>> successor_map;

        func->for_each_block([&](const auto &basic_block) {
            auto &br = basic_block->get_instructions_ref().back();

            if (br->get_ins_type() != ir::Instruction::InstructionType::BR) {
                return;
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
        });

        // set predecessors and successors
        func->for_each_block([&](const auto &basic_block) {
            basic_block->set_successors(to_weak_vector(successor_map[basic_block]));
            basic_block->set_predecessors(to_weak_vector(predecessor_map[basic_block]));
        });
    });
}

void RemoveUnreachableBasicBlocks::run(ir::Module *module) {
    logger::INFO("RemoveUnreachableBasicBlocks::run");

    module->for_each_func([&](const auto &func) {
        // create a map to check if basic blocks are reachable
        std::unordered_map<std::shared_ptr<ir::BasicBlock>, bool> reachable_map;
        func->for_each_block([&](const auto &basic_block) { reachable_map.emplace(basic_block, false); });

        // check reachability
        check_reachable(func->get_basic_blocks_ref().front(), reachable_map);

        // remove unreachable basic blocks
        for (const auto &p : reachable_map) {
            if (!p.second) {
                util::remove_basic_block(p.first);
            }
        }
    });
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

void DominanceAnalyzation::run(ir::Module *module) {
    logger::INFO("DominanceAnalyzation::run");

    module->for_each_func([&](const auto &func) {
        build_dominance(func);
        build_immediate_dominance(func);
        build_dominance_frontier(func);
    });
}

void DominanceAnalyzation::build_dominance(std::shared_ptr<ir::Function> func) {
    func->for_each_block([&](const auto &dominator) {
        std::vector<std::shared_ptr<ir::BasicBlock>> reachable;
        build_reachable(reachable, func->get_basic_blocks_ref().front(), dominator);

        // dominated = all - reachable
        std::vector<std::shared_ptr<ir::BasicBlock>> dominated;
        func->for_each_block([&](const auto &bb) {
            if (std::find(reachable.begin(), reachable.end(), bb) == reachable.end()) {
                dominated.push_back(bb);
            }
        });

        dominator->set_dominated(to_weak_vector(dominated));
    });
}

void DominanceAnalyzation::build_immediate_dominance(std::shared_ptr<ir::Function> func) {
    std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::shared_ptr<ir::BasicBlock>> immediate_dominator_map;
    std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>>
        immediate_dominated_map;

    for (const auto &dominator : func->get_basic_blocks_ref()) {
        for (const auto &weak_dominated : dominator->get_dominated_ref()) {
            std::shared_ptr<ir::BasicBlock> dominated = weak_dominated.lock();
            if (dominator->is_immediate_dominator_of(dominated)) {
                immediate_dominator_map[dominated] = dominator;
                immediate_dominated_map[dominator].push_back(dominated);
            }
        }
    }

    for (const auto &basic_block : func->get_basic_blocks_ref()) {
        basic_block->set_immediate_dominator(immediate_dominator_map[basic_block]);
        basic_block->set_immediate_dominated(to_weak_vector(immediate_dominated_map[basic_block]));
    }

    build_dominance_depth(func->get_basic_blocks_ref().front(), 0);
}

void DominanceAnalyzation::build_dominance_frontier(std::shared_ptr<ir::Function> func) {
    std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>>
        dominance_frontier_map;

    for (const auto &basic_block : func->get_basic_blocks_ref()) {
        for (const auto &weak_successor : basic_block->get_successors_ref()) {
            auto successor = weak_successor.lock();
            auto predecessor = basic_block;

            // predecessor dominates the predecessor of successor and does not strictly dominate successor
            while (!predecessor->dominates(successor) || predecessor == successor) {
                dominance_frontier_map[predecessor].push_back(successor);
                predecessor = predecessor->get_immediate_dominator().lock();
            }
        }
    }

    for (const auto &basic_block : func->get_basic_blocks_ref()) {
        basic_block->set_dominance_frontier(to_weak_vector(dominance_frontier_map[basic_block]));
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

void DominanceAnalyzation::build_dominance_depth(std::shared_ptr<ir::BasicBlock> root, int current_depth) {
    root->set_dominance_depth(current_depth);

    for (const std::weak_ptr<ir::BasicBlock> &immediate_dominated : root->get_immediate_dominated_ref()) {
        build_dominance_depth(immediate_dominated.lock(), current_depth + 1);
    }
}

void Mem2Reg::run(ir::Module *module) {
    logger::INFO("Mem2Reg::run");

    module->for_each_func([&](const auto &func) {
        func->for_each_block([&](const auto &basic_block) {
            basic_block->for_each_instruction([&](const auto &ins) {
                if (ins->get_ins_type() == ir::Instruction::InstructionType::ALLOCA) {
                    auto alloca = std::dynamic_pointer_cast<ir::Alloca>(ins);
                    if (alloca->get_content_type() == ir::IntegerType::get(32) ||
                        alloca->get_content_type() == ir::FloatType::get()) {
                        init(alloca);
                        insert_phi(alloca);
                    }
                }
            });
        });
        // rename only once for each function
        std::unordered_map<std::shared_ptr<ir::BasicBlock>, bool> visited;
        for (const auto &basic_block : func->get_basic_blocks_ref()) {
            visited[basic_block] = false;
        }

        // init for each alloca
        std::unordered_map<std::shared_ptr<ir::Alloca>, std::shared_ptr<ir::Value>> saved_values;
        for (const auto &alloca : allocas) {
            saved_values[alloca] = ir::get_zero(alloca->get_content_type());
        }

        rename(func->get_basic_blocks().front(), saved_values, visited);

        // release all shared_ptr
        cleanup();
    });
}

void Mem2Reg::init(std::shared_ptr<ir::Alloca> alloca) {
    allocas.push_back(alloca);
    for (const auto &user : alloca->get_users_ref()) {
        if (auto store = std::dynamic_pointer_cast<ir::Store>(user.lock())) {
            if (!contains(def_basic_blocks[alloca], store->get_parent_block().lock())) {
                def_basic_blocks[alloca].push_back(store->get_parent_block().lock());
            }
        }
    }
}

void Mem2Reg::insert_phi(std::shared_ptr<ir::Alloca> alloca) {
    // basic block with phi inserted
    std::vector<std::shared_ptr<ir::BasicBlock>> inserted_basic_blocks;

    // unhandled basic blocks
    auto unhandled_basic_blocks = std::deque(def_basic_blocks[alloca].begin(), def_basic_blocks[alloca].end());

    while (!unhandled_basic_blocks.empty()) {
        auto basic_block = unhandled_basic_blocks.front();
        unhandled_basic_blocks.pop_front();
        for (const auto &weak_dominance_frontier_basic_block : basic_block->get_dominance_frontier_ref()) {
            if (auto dominance_frontier_basic_block = weak_dominance_frontier_basic_block.lock()) {
                // if not handled yet
                if (!contains(inserted_basic_blocks, dominance_frontier_basic_block)) {
                    // init values
                    const auto n = dominance_frontier_basic_block->get_predecessors_ref().size();
                    auto init_values =
                        std::vector<std::shared_ptr<ir::Value>>(n, ir::get_zero(alloca->get_content_type()));

                    // phi
                    auto phi = ir::Phi::create(
                        dominance_frontier_basic_block, init_values, alloca->get_content_type(), util::gen_phi_name());

                    // add phi to the head of the dominance frontier basic block
                    dominance_frontier_basic_block->get_instructions_ref().insert(
                        dominance_frontier_basic_block->get_instructions_ref().begin(), phi);

                    // map phi to alloca
                    phi_to_alloca[phi] = alloca;

                    // finish inserting phi
                    inserted_basic_blocks.push_back(dominance_frontier_basic_block);

                    // this dominance frontier basic block may still need to be handled
                    if (!contains(def_basic_blocks[alloca], dominance_frontier_basic_block)) {
                        unhandled_basic_blocks.push_back(dominance_frontier_basic_block);
                    }
                }
            }
        }
    }
}

void Mem2Reg::rename(const std::shared_ptr<ir::BasicBlock> &root,
                     std::unordered_map<std::shared_ptr<ir::Alloca>, std::shared_ptr<ir::Value>> saved_values,
                     std::unordered_map<std::shared_ptr<ir::BasicBlock>, bool> visited) {
    visited[root] = true;
    std::vector<std::shared_ptr<ir::Instruction>> instruction_to_remove;
    for (const auto &instruction : root->get_instructions_ref()) {
        // load: update use and remove
        if (instruction->get_ins_type() == ir::Instruction::InstructionType::LOAD) {
            // continue if load doesn't use an alloca
            auto operand = std::dynamic_pointer_cast<ir::Instruction>(instruction->get_operands_ref()[0]);
            if (!operand || operand->get_ins_type() != ir::Instruction::InstructionType::ALLOCA) {
                continue;
            }

            // continue if alloca is not allocating i32 or float
            auto alloca = std::dynamic_pointer_cast<ir::Alloca>(operand);
            if (alloca->get_content_type() != ir::IntegerType::get(32) &&
                alloca->get_content_type() != ir::FloatType::get()) {
                continue;
            }

            // replace alloca operand with new value
            util::replace_all_uses_with(instruction, saved_values[alloca]);
            instruction_to_remove.push_back(instruction);
        }
        // store: save and remove
        else if (instruction->get_ins_type() == ir::Instruction::InstructionType::STORE) {
            // continue if store doesn't use an alloca
            auto operand = std::dynamic_pointer_cast<ir::Instruction>(instruction->get_operands_ref()[1]);
            if (!operand || operand->get_ins_type() != ir::Instruction::InstructionType::ALLOCA) {
                continue;
            }

            // continue if alloca is not allocating i32 or float
            auto alloca = std::dynamic_pointer_cast<ir::Alloca>(operand);
            if (alloca->get_content_type() != ir::IntegerType::get(32) &&
                alloca->get_content_type() != ir::FloatType::get()) {
                continue;
            }

            // save value
            saved_values[alloca] = instruction->get_operands_ref()[0];

            // remove
            instruction_to_remove.push_back(instruction);
        }
        // phi: save
        else if (instruction->get_ins_type() == ir::Instruction::InstructionType::PHI) {
            auto &alloca = phi_to_alloca[std::dynamic_pointer_cast<ir::Phi>(instruction)];
            if (alloca) {
                saved_values[alloca] = instruction;
            }
        }
        // alloca: remove
        else if (instruction->get_ins_type() == ir::Instruction::InstructionType::ALLOCA) {
            if (def_basic_blocks.find(std::dynamic_pointer_cast<ir::Alloca>(instruction)) != def_basic_blocks.end()) {
                instruction_to_remove.push_back(instruction);
            }
        }
    }

    // update phi
    for (const auto &successor : root->get_successors_ref()) {
        for (const auto &instruction : successor.lock()->get_instructions_ref()) {
            if (!(instruction->get_ins_type() == ir::Instruction::InstructionType::PHI)) {
                continue;
            }
            auto phi = std::dynamic_pointer_cast<ir::Phi>(instruction);
            auto &alloca = phi_to_alloca[std::dynamic_pointer_cast<ir::Phi>(instruction)];
            if (alloca) {
                util::substitute_for_phi(phi, root, saved_values[alloca]);
            }
        }
    }

    // remove
    for (const auto &instruction : instruction_to_remove) {
        util::remove_instruction(instruction);
    }

    // dfs
    for (const auto &weak_successor : root->get_immediate_dominated_ref()) {
        if (auto successor = weak_successor.lock()) {
            if (!visited[successor]) {
                rename(successor, saved_values, visited);
            }
        }
    }
}

void Mem2Reg::cleanup() {
    allocas.clear();
    def_basic_blocks.clear();
    phi_to_alloca.clear();
}
}  // namespace opt::pass
