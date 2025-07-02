// #include "pass.hpp"

// #include <algorithm>
// #include <vector>

// #include "ir/instruction.hpp"
// #include "log.hpp"
// #include "opt_util.hpp"
// #include "util.hpp"

// namespace opt::pass {
// void RemoveUnreachableInstructions::run(ir::Module *module) {
//     logger::INFO("RemoveUnreachableInstructions::run");

//     module->for_each_func([&](const auto &func) {
//         func->for_each_block([&](const auto &basic_block) {
//             bool reachable = true;
//             std::vector<std::shared_ptr<ir::Instruction>> new_instructions;
//             new_instructions.reserve(basic_block->get_instructions().size());
//             basic_block->for_each_instruction([&](const auto &ins) {
//                 if (!reachable) {
//                     util::remove_instruction(ins);
//                     return;
//                 }
//                 new_instructions.push_back(ins);
//                 if (ins->get_ins_type() == ir::Instruction::InstructionType::BR ||
//                     ins->get_ins_type() == ir::Instruction::InstructionType::RET) {
//                     reachable = false;
//                 }
//             });
//             basic_block->get_instructions_ref() = std::move(new_instructions);
//         });
//     });
// }

// void ControlFlowGraphAnalyzation::run(ir::Module *module) {
//     logger::INFO("ControlFlowGraphAnalyzation::run");

//     module->for_each_func([&](const auto &func) {
//         std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>>
//             predecessor_map;
//         std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>>
//         successor_map;

//         func->for_each_block([&](const auto &basic_block) {
//             auto &br = basic_block->get_instructions_ref().back();

//             if (br->get_ins_type() != ir::Instruction::InstructionType::BR) {
//                 return;
//             }
//             const auto br_ins = std::dynamic_pointer_cast<ir::Br>(br);

//             // conditional br
//             if (br->get_operands_ref().size() > 1) {
//                 if (auto if_basic_block =
//                 std::dynamic_pointer_cast<ir::BasicBlock>(br_ins->get_operands_ref().at(1))) {
//                     successor_map[basic_block].push_back(if_basic_block);
//                     predecessor_map[if_basic_block].push_back(basic_block);
//                 }
//                 if (auto else_basic_block =
//                         std::dynamic_pointer_cast<ir::BasicBlock>(br_ins->get_operands_ref().at(2))) {
//                     successor_map[basic_block].push_back(else_basic_block);
//                     predecessor_map[else_basic_block].push_back(basic_block);
//                 }
//             }
//             // unconditional br
//             else if (br->get_operands_ref().size() == 1) {
//                 auto target = br_ins->get_operands_ref().front();
//                 if (auto target_basic_block = std::dynamic_pointer_cast<ir::BasicBlock>(target)) {
//                     successor_map[basic_block].push_back(target_basic_block);
//                     predecessor_map[target_basic_block].push_back(basic_block);
//                 }
//             } else {
//                 __builtin_unreachable();
//             }
//         });

//         // set predecessors and successors
//         func->for_each_block([&](const auto &basic_block) {
//             basic_block->set_successors(to_weak_vector(successor_map[basic_block]));
//             basic_block->set_predecessors(to_weak_vector(predecessor_map[basic_block]));
//         });
//     });
// }

// void RemoveUnreachableBasicBlocks::run(ir::Module *module) {
//     logger::INFO("RemoveUnreachableBasicBlocks::run");

//     module->for_each_func([&](const auto &func) {
//         // create a map to check if basic blocks are reachable
//         std::unordered_map<std::shared_ptr<ir::BasicBlock>, bool> reachable_map;
//         func->for_each_block([&](const auto &basic_block) { reachable_map.emplace(basic_block, false); });

//         // check reachability
//         check_reachable(func->get_basic_blocks_ref().front(), reachable_map);

//         // remove unreachable basic blocks
//         for (const auto &p : reachable_map) {
//             if (!p.second) {
//                 util::remove_basic_block(p.first);
//             }
//         }
//     });
// }

// void RemoveUnreachableBasicBlocks::check_reachable(
//     const std::shared_ptr<ir::BasicBlock> &basic_block,
//     std::unordered_map<std::shared_ptr<ir::BasicBlock>, bool> &reachable_map) {
//     // if is already reachable, return
//     if (reachable_map[basic_block]) {
//         return;
//     }

//     // set reachable
//     reachable_map[basic_block] = true;

//     // check successors
//     for (const std::weak_ptr<ir::BasicBlock> &weak_successor : basic_block->get_successors_ref()) {
//         if (std::shared_ptr<ir::BasicBlock> suc = weak_successor.lock()) {
//             check_reachable(suc, reachable_map);
//         }
//     }
// }

// void DominanceAnalyzation::run(ir::Module *module) {
//     logger::INFO("DominanceAnalyzation::run");

//     module->for_each_func([&](const auto &func) {
//         build_dominance(func);
//         build_immediate_dominance(func);
//         // build_dominance_frontier(func);
//     });
// }

// void DominanceAnalyzation::build_dominance(std::shared_ptr<ir::Function> func) {
//     func->for_each_block([&](const auto &dominator) {
//         std::vector<std::shared_ptr<ir::BasicBlock>> reachable;
//         build_reachable(reachable, func->get_basic_blocks().at(0), dominator);

//         // dominated = all - reachable
//         std::vector<std::shared_ptr<ir::BasicBlock>> dominated;
//         func->for_each_block([&](const auto &bb) {
//             if (std::find(reachable.begin(), reachable.end(), bb) == reachable.end()) {
//                 dominated.push_back(bb);
//             }
//         });

//         dominator->set_dominated(to_weak_vector(dominated));
//     });
// }

// void DominanceAnalyzation::build_immediate_dominance(std::shared_ptr<ir::Function> func) {
//     std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::shared_ptr<ir::BasicBlock>> immediate_dominator_map;
//     std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>>
//         immediate_dominated_map;

//     for (const auto &dominator : func->get_basic_blocks_ref()) {
//         for (const auto &weak_dominated : dominator->get_dominated_ref()) {
//             std::shared_ptr<ir::BasicBlock> dominated = weak_dominated.lock();
//             if (dominator->is_immediate_dominator_of(dominated)) {
//                 immediate_dominator_map[dominated] = dominator;
//                 immediate_dominated_map[dominator].push_back(dominated);
//             }
//         }
//     }

//     for (const auto &basic_block : func->get_basic_blocks_ref()) {
//         basic_block->set_immediate_dominator(immediate_dominator_map[basic_block]);
//         basic_block->set_immediate_dominated(to_weak_vector(immediate_dominated_map[basic_block]));
//     }

//     build_dominance_depth(func->get_basic_blocks().at(0), 0);
// }

// void DominanceAnalyzation::build_dominance_frontier(std::shared_ptr<ir::Function> func) {
//     std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::vector<std::shared_ptr<ir::BasicBlock>>>
//         dominance_frontier_map;

//     for (const auto &basic_block : func->get_basic_blocks_ref()) {
//         for (const auto &weak_successor : basic_block->get_successors_ref()) {
//             auto successor = weak_successor.lock();
//             auto predecessor = basic_block;

//             // predecessor dominates the predecessor of successor and does not strictly dominate successor
//             while (!predecessor->dominates(successor) || predecessor == successor) {
//                 dominance_frontier_map[predecessor].push_back(successor);
//                 predecessor = predecessor->get_immediate_dominator().lock();
//             }
//         }
//     }

//     for (const auto &basic_block : func->get_basic_blocks_ref()) {
//         basic_block->set_dominance_frontier(to_weak_vector(dominance_frontier_map[basic_block]));
//     }
// }

// void DominanceAnalyzation::build_reachable(std::vector<std::shared_ptr<ir::BasicBlock>> &reachable,
//                                            const std::shared_ptr<ir::BasicBlock> &root,
//                                            const std::shared_ptr<ir::BasicBlock> &dominator) {
//     if (root == dominator) {
//         return;
//     }
//     reachable.push_back(root);

//     // dfs
//     for (const std::weak_ptr<ir::BasicBlock> &weak_successor : root->get_successors_ref()) {
//         if (std::shared_ptr<ir::BasicBlock> successor = weak_successor.lock()) {
//             if (std::find(reachable.begin(), reachable.end(), successor) == reachable.end()) {
//                 build_reachable(reachable, successor, dominator);
//             }
//         }
//     }
// }

// void DominanceAnalyzation::build_dominance_depth(std::shared_ptr<ir::BasicBlock> root, int current_depth) {
//     root->set_dominance_depth(current_depth);

//     for (const std::weak_ptr<ir::BasicBlock> &immediate_dominated : root->get_immediate_dominated_ref()) {
//         build_dominance_depth(immediate_dominated.lock(), current_depth + 1);
//     }
// }

// void Mem2Reg::run(ir::Module *module) {
//     logger::INFO("Mem2Reg::run");

//     module->for_each_func([&](const auto &func) { auto &basic_blocks = func->get_basic_blocks_ref(); });
// }
// }  // namespace opt::pass
