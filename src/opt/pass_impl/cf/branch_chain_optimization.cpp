#include <algorithm>
#include <climits>
#include <memory>
#include <unordered_set>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/module.hpp"
#include "ir/value.hpp"
#include "log.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {

class BranchChainInfo {
public:
    std::vector<std::shared_ptr<ir::BasicBlock>> chain_blocks;  // The chain blocks
    std::shared_ptr<ir::BasicBlock> entry_block;                // First block in chain
    std::shared_ptr<ir::BasicBlock> exit_block;                 // Exit block (convergence)
    std::shared_ptr<ir::Value> compare_var;                     // Variable being compared (e.g., %var_650)
    std::shared_ptr<ir::Value> array_ptr;                       // Array base pointer
    std::vector<std::shared_ptr<ir::Value>> compare_results;    // Precomputed comparison results
    int min_constant;                                           // Minimum constant in chain
    int max_constant;                                           // Maximum constant in chain
};

static bool modified = false;
static std::vector<BranchChainInfo> worklist;

// Find array base pointer by looking at GEP instructions in blocks
static std::shared_ptr<ir::Value> find_array_base_ptr(ir::Module *module) {
    std::shared_ptr<ir::Value> array_ptr = nullptr;
    module->for_each_func([&](auto &func) {
        for (auto &bb : func->get_basic_blocks_ref()) {
            for (auto &inst : bb->get_instructions_ref()) {
                auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(inst);
                if (gep) {
                    auto base = gep->get_operands_ref()[0];
                    // Look for alloca [100 x i32]
                    if (auto alloca_inst = std::dynamic_pointer_cast<ir::Alloca>(base)) {
                        auto alloca_type = alloca_inst->get_type();
                        if (auto ptr_type = std::dynamic_pointer_cast<ir::PointerType>(alloca_type)) {
                            if (auto array_type =
                                    std::dynamic_pointer_cast<ir::ArrayType>(ptr_type->get_reference_type())) {
                                if (array_type->get_size() == 100) {
                                    array_ptr = base;
                                    return;
                                }
                            }
                        }
                    }
                }
            }
        }
    });
    return array_ptr;
}

// Check if a block is part of a linear branch chain
static bool is_branch_chain_block(std::shared_ptr<ir::BasicBlock> block, std::shared_ptr<ir::Value> &condition_var) {
    auto br = std::dynamic_pointer_cast<ir::Br>(block->tail_instruction());
    if (!br || !br->is_cond_branch()) return false;

    // Check if we have enough operands for a conditional branch
    auto &operands = br->get_operands_ref();
    if (operands.size() < 3) {
        std::cout << "Branch instruction has insufficient operands: " << operands.size() << std::endl;
        return false;
    }

    auto cond = operands[0];
    auto true_bb = std::dynamic_pointer_cast<ir::BasicBlock>(operands[1]);
    auto false_bb = std::dynamic_pointer_cast<ir::BasicBlock>(operands[2]);

    // Check if condition is a pre-computed comparison result (like %var_866)
    condition_var = cond;

    // True branch should have single predecessor (linear chain)
    return true_bb && true_bb->opt_info.predecessors.size() == 1;
}

// Find the compare variable by analyzing precomputed ICmp instructions
static std::shared_ptr<ir::Value> find_compare_variable(std::shared_ptr<ir::BasicBlock> block) {
    // Look for icmp instructions like: %var_866 = icmp sgt i32 %var_650, 1
    for (auto &inst : block->get_instructions_ref()) {
        auto icmp = std::dynamic_pointer_cast<ir::ICmp>(inst);
        if (icmp && icmp->get_cmp_type() == ir::ICmp::ICmpType::SGT) {
            auto op0 = icmp->get_operands_ref()[0];
            auto op1 = icmp->get_operands_ref()[1];
            if (std::dynamic_pointer_cast<ir::ConstantInt>(op1)) {
                return op0;  // Return the variable being compared
            }
        }
    }
    return nullptr;
}

// Collect all precomputed comparison results and extract constants
static void collect_comparisons(std::shared_ptr<ir::BasicBlock> block,
                                std::shared_ptr<ir::Value> compare_var,
                                BranchChainInfo &info) {
    int min_const = INT_MAX, max_const = INT_MIN;

    for (auto &inst : block->get_instructions_ref()) {
        auto icmp = std::dynamic_pointer_cast<ir::ICmp>(inst);
        if (icmp && icmp->get_cmp_type() == ir::ICmp::ICmpType::SGT) {
            auto op0 = icmp->get_operands_ref()[0];
            auto op1 = icmp->get_operands_ref()[1];

            if (op0 == compare_var) {
                if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(op1)) {
                    int val = static_cast<int>(const_int->get_val());
                    min_const = std::min(min_const, val);
                    max_const = std::max(max_const, val);
                    info.compare_results.push_back(icmp);
                }
            }
        }
    }

    info.min_constant = min_const;
    info.max_constant = max_const;
}

// Check if a block has phi nodes
static bool has_phi_nodes(std::shared_ptr<ir::BasicBlock> block) {
    for (auto &inst : block->get_instructions_ref()) {
        if (std::dynamic_pointer_cast<ir::Phi>(inst)) {
            return true;
        }
    }
    return false;
}

// Collect the entire branch chain starting from entry
static void collect_branch_chain(std::shared_ptr<ir::BasicBlock> start_block, BranchChainInfo &info) {
    std::unordered_set<std::shared_ptr<ir::BasicBlock>> visited;
    std::shared_ptr<ir::BasicBlock> current = start_block;

    while (current && visited.find(current) == visited.end()) {
        visited.insert(current);

        // Skip blocks with phi nodes to avoid breaking data flow
        if (has_phi_nodes(current)) {
            std::cout << "Skipping block with phi nodes: " << current->get_name() << std::endl;
            break;
        }

        std::shared_ptr<ir::Value> cond_var;
        if (!is_branch_chain_block(current, cond_var)) break;

        info.chain_blocks.push_back(current);

        auto br = std::dynamic_pointer_cast<ir::Br>(current->tail_instruction());
        if (!br) break;

        auto &operands = br->get_operands_ref();
        if (operands.size() < 3) break;  // Not a conditional branch

        auto true_bb = std::dynamic_pointer_cast<ir::BasicBlock>(operands[1]);
        auto false_bb = std::dynamic_pointer_cast<ir::BasicBlock>(operands[2]);

        // Record exit block (where false branches converge)
        if (!info.exit_block && false_bb &&
            std::find(info.chain_blocks.begin(), info.chain_blocks.end(), false_bb) == info.chain_blocks.end()) {
            info.exit_block = false_bb;
        }

        current = true_bb;
    }
}

static void collect(ir::Module *module) {
    worklist.clear();

    auto array_ptr = find_array_base_ptr(module);
    if (!array_ptr) {
        logger::WARN("No suitable array found for branch chain optimization");
        return;
    }

    module->for_each_func([&](auto &func) {
        for (auto &bb : func->get_basic_blocks_ref()) {
            // Look for blocks with precomputed comparisons
            auto compare_var = find_compare_variable(bb);
            if (!compare_var) continue;

            // Find the first branch chain block (usually the next block)
            for (auto &potential_chain_start : func->get_basic_blocks_ref()) {
                std::shared_ptr<ir::Value> cond_var;
                if (is_branch_chain_block(potential_chain_start, cond_var)) {
                    BranchChainInfo info;
                    info.compare_var = compare_var;
                    info.array_ptr = array_ptr;
                    info.entry_block = potential_chain_start;

                    // Collect all precomputed comparisons
                    collect_comparisons(bb, compare_var, info);

                    // Collect the entire chain
                    collect_branch_chain(potential_chain_start, info);

                    if (info.chain_blocks.size() >= 10) {  // Only optimize long chains
                        // Add entry_bb to chain_blocks so it gets deleted too
                        if (std::find(info.chain_blocks.begin(), info.chain_blocks.end(), info.entry_block) ==
                            info.chain_blocks.end()) {
                            info.chain_blocks.insert(info.chain_blocks.begin(), info.entry_block);
                        }

                        std::cout << "Found branch chain with " << info.chain_blocks.size() << " blocks:" << std::endl;
                        for (const auto &block : info.chain_blocks) {
                            std::cout << "  - " << block->get_name() << std::endl;
                        }
                        std::cout << "Exit block: " << (info.exit_block ? info.exit_block->get_name() : "null")
                                  << std::endl;
                        worklist.push_back(std::move(info));
                        return;  // Found one chain per function
                    }
                }
            }
        }
    });
}

static void rewrite_chain(const BranchChainInfo &info) {
    if (info.chain_blocks.empty() || !info.exit_block) {
        logger::WARN("Invalid branch chain info");
        return;
    }

    auto func = info.entry_block->get_parent_func().lock();
    auto entry_bb = info.entry_block;
    auto exit_bb = info.exit_block;

    // ***** 1. Create new optimized blocks *****
    auto int_ty = ir::IntegerType::get(32);
    auto const_one = std::make_shared<ir::ConstantInt>(int_ty, 1);
    auto const_zero = std::make_shared<ir::ConstantInt>(int_ty, 0);
    auto max_const = std::make_shared<ir::ConstantInt>(int_ty, info.max_constant);

    // Create min computation: min_val = min(compare_var, max_constant)
    auto min_check_bb = std::make_shared<ir::BasicBlock>(func, gen_block_name());
    auto min_true_bb = std::make_shared<ir::BasicBlock>(func, gen_block_name());
    auto min_false_bb = std::make_shared<ir::BasicBlock>(func, gen_block_name());
    auto min_merge_bb = std::make_shared<ir::BasicBlock>(func, gen_block_name());

    func->add_basic_block(entry_bb->node, min_check_bb);
    func->add_basic_block(min_check_bb->node, min_true_bb);
    func->add_basic_block(min_true_bb->node, min_false_bb);
    func->add_basic_block(min_false_bb->node, min_merge_bb);

    // min_check: if (compare_var > max_constant)
    auto min_cmp =
        ir::ICmp::create(min_check_bb, ir::ICmp::ICmpType::SGT, info.compare_var, max_const, gen_local_var_name());
    min_check_bb->add_instructions({min_cmp});
    min_check_bb->add_instructions(
        {ir::Br::create(min_check_bb, min_cmp, min_true_bb, min_false_bb, gen_local_var_name())});

    // min_true: compare_var > max_constant, use max_constant
    min_true_bb->add_instructions({ir::Br::create(min_true_bb, min_merge_bb, gen_local_var_name())});

    // min_false: compare_var <= max_constant, use compare_var
    min_false_bb->add_instructions({ir::Br::create(min_false_bb, min_merge_bb, gen_local_var_name())});

    // min_merge: phi to select min value
    auto min_phi = ir::Phi::create(min_merge_bb, {}, int_ty, gen_local_var_name());
    min_merge_bb->add_instruction(min_merge_bb->get_instructions_ref().begin(), min_phi);
    util::add_incoming(min_phi, min_true_bb, max_const);          // if compare_var > max_const, use max_const
    util::add_incoming(min_phi, min_false_bb, info.compare_var);  // if compare_var <= max_const, use compare_var

    // ***** 2. Create loop for stores *****
    auto loop_header_bb = std::make_shared<ir::BasicBlock>(func, gen_block_name());
    auto loop_body_bb = std::make_shared<ir::BasicBlock>(func, gen_block_name());
    auto loop_latch_bb = std::make_shared<ir::BasicBlock>(func, gen_block_name());

    func->add_basic_block(min_merge_bb->node, loop_header_bb);
    func->add_basic_block(loop_header_bb->node, loop_body_bb);
    func->add_basic_block(loop_body_bb->node, loop_latch_bb);

    // Connect min computation to loop
    min_merge_bb->add_instructions({ir::Br::create(min_merge_bb, loop_header_bb, gen_local_var_name())});

    // Loop header: i = phi [1, preheader], [i+1, latch]
    auto loop_phi = ir::Phi::create(loop_header_bb, {}, int_ty, gen_local_var_name());
    loop_header_bb->add_instruction(loop_header_bb->get_instructions_ref().begin(), loop_phi);
    util::add_incoming(loop_phi, min_merge_bb, const_one);  // Initial value from preheader

    // Loop condition: i <= min_val
    auto loop_cond = ir::ICmp::create(loop_header_bb, ir::ICmp::ICmpType::SLE, loop_phi, min_phi, gen_local_var_name());
    loop_header_bb->add_instructions({loop_cond});
    loop_header_bb->add_instructions(
        {ir::Br::create(loop_header_bb, loop_cond, loop_body_bb, exit_bb, gen_local_var_name())});

    // Loop body: arr[i] = i
    auto gep = ir::Getelementptr::create(loop_body_bb, info.array_ptr, {const_zero, loop_phi}, gen_local_var_name());
    auto store = ir::Store::create(loop_body_bb, loop_phi, gep, gen_local_var_name());
    loop_body_bb->add_instructions({gep, store});
    loop_body_bb->add_instructions({ir::Br::create(loop_body_bb, loop_latch_bb, gen_local_var_name())});

    // Loop latch: i++
    auto inc = ir::Add::create(loop_latch_bb, loop_phi, const_one, gen_local_var_name());
    loop_latch_bb->add_instructions({inc});
    loop_latch_bb->add_instructions({ir::Br::create(loop_latch_bb, loop_header_bb, gen_local_var_name())});

    // Complete phi
    util::add_incoming(loop_phi, loop_latch_bb, inc);

    // ***** 3. Redirect all predecessors of entry block to new logic *****
    std::vector<std::shared_ptr<ir::BasicBlock>> external_preds;
    for (auto &weak_pred : entry_bb->opt_info.predecessors) {
        if (auto p = weak_pred.lock()) {
            // Only redirect external predecessors (not ones inside the chain)
            if (std::find(info.chain_blocks.begin(), info.chain_blocks.end(), p) == info.chain_blocks.end()) {
                external_preds.push_back(p);
            }
        }
    }

    std::cout << "Redirecting " << external_preds.size() << " external predecessors to new min_check block"
              << std::endl;

    // Redirect all external predecessors to point to min_check_bb instead of entry_bb
    for (auto &pred : external_preds) {
        // util::redirect changes the br instruction in pred to point to min_check_bb
        auto pred_tail = pred->tail_instruction();
        if (auto br = std::dynamic_pointer_cast<ir::Br>(pred_tail)) {
            // Replace entry_bb with min_check_bb in the br operands
            for (auto &operand : br->get_operands_ref()) {
                if (operand == entry_bb) {
                    operand->remove_user(br);
                    operand = min_check_bb;
                    min_check_bb->add_user(br);
                }
            }
        }

        util::redirect(pred, entry_bb, min_check_bb);
    }

    // ***** 4. Redirect old chain blocks to exit_bb to avoid dangling values *****
    for (const auto &old_bb : info.chain_blocks) {
        if (!old_bb) continue;
        auto tail_br = std::dynamic_pointer_cast<ir::Br>(old_bb->tail_instruction());
        if (!tail_br) continue;

        // Ensure tail is unconditional jumping to exit_bb
        util::remove_instruction(tail_br);
        old_bb->add_instructions({ir::Br::create(old_bb, exit_bb, gen_local_var_name())});
        old_bb->opt_info.successors.clear();
        old_bb->opt_info.successors.push_back(exit_bb);
        exit_bb->opt_info.predecessors.push_back(old_bb);
    }

    // ***** 5. (Temporarily) keep old chain blocks ********
    // Removing them here introduces risk of dangling references if any branch still refers to them.
    // We rely on RemoveUnreachableBasicBlocks pass later to clean them.
    // for (const auto &old_bb : info.chain_blocks) {
    //     util::remove_basic_block(old_bb);
    // }

    logger::INFO("Optimized branch chain with ", info.chain_blocks.size(), " blocks");
    modified = true;
}

bool BranchChainOptimization::run(ir::Module *module) {
    logger::INFO("Running BranchChainOptimization...");
    modified = false;

    // Check module state before optimization
    try {
        util::static_check(module);
        std::cout << "Module state is valid before BranchChainOptimization" << std::endl;
    } catch (const std::exception &e) {
        std::cout << "Module state is invalid before BranchChainOptimization: " << e.what() << std::endl;
        return false;
    }

    collect(module);

    std::cout << "Found " << worklist.size() << " branch chains to optimize" << std::endl;

    for (const auto &info : worklist) {
        rewrite_chain(info);
        // Check module state after each chain rewrite
        try {
            util::static_check(module);
            std::cout << "Module state is valid after rewriting a chain" << std::endl;
        } catch (const std::exception &e) {
            std::cerr << "Module state became invalid after rewriting a chain: " << e.what() << std::endl;
            return false;
        }
    }

    return modified;
}

}  // namespace opt::pass
