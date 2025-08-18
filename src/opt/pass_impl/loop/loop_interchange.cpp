#include <algorithm>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/support.hpp"
#include "ir/value.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {

class LoopInterchangeImpl {
private:
    static ir::opt_support::SCEVInfo *scev_info;
    static std::shared_ptr<ir::Phi> outer_indvar;
    static std::shared_ptr<ir::ICmp> outer_indvar_cmp;
    static std::shared_ptr<ir::Instruction> outer_inc;

    static std::shared_ptr<ir::Phi> inner_indvar;
    static std::shared_ptr<ir::ICmp> inner_indvar_cmp;
    static std::shared_ptr<ir::Instruction> inner_inc;

    static bool is_complex;
    static int outer_cost;
    static int inner_cost;

public:
    static bool run_on_func(std::shared_ptr<ir::Function> function, ir::Module *module);
    static bool try_interchange_loop(std::shared_ptr<ir::opt_support::LoopInfo> loop);
    static bool can_transform(std::shared_ptr<ir::opt_support::LoopInfo> loop);
    static void dfs_eval(std::shared_ptr<ir::Value> val, int cost, std::shared_ptr<ir::opt_support::LoopInfo> loop);
    static bool down_outer_inst(std::shared_ptr<ir::opt_support::LoopInfo> father,
                                std::shared_ptr<ir::opt_support::LoopInfo> child);
    static bool embed_outer_inst(std::shared_ptr<ir::opt_support::LoopInfo> father,
                                 std::shared_ptr<ir::opt_support::LoopInfo> child);

private:
    static std::shared_ptr<ir::Instruction> only_sum_add;
    static std::shared_ptr<ir::Value> load_val;
    static std::shared_ptr<ir::Value> addr_val;

    static bool is_only_sum(std::shared_ptr<ir::Value> inst, std::shared_ptr<ir::opt_support::LoopInfo> loop);
    static bool collect_operands(std::shared_ptr<ir::opt_support::LoopInfo> loop,
                                 std::shared_ptr<ir::BasicBlock> block,
                                 std::shared_ptr<ir::Value> val,
                                 std::vector<std::shared_ptr<ir::Instruction>> &ret);
    static std::shared_ptr<ir::BasicBlock> get_single_exit(std::shared_ptr<ir::opt_support::LoopInfo> loop);
    static std::shared_ptr<ir::BasicBlock> get_latch(std::shared_ptr<ir::opt_support::LoopInfo> loop);
    static std::shared_ptr<ir::BasicBlock> get_body_entry(std::shared_ptr<ir::opt_support::LoopInfo> loop);
    static std::shared_ptr<ir::BasicBlock> find_simple_exit(std::shared_ptr<ir::opt_support::LoopInfo> loop);
    static void fix_phi_operands_after_interchange(std::shared_ptr<ir::opt_support::LoopInfo> outer_loop,
                                                   std::shared_ptr<ir::opt_support::LoopInfo> inner_loop);
};

// Static member definitions
ir::opt_support::SCEVInfo *LoopInterchangeImpl::scev_info = nullptr;
std::shared_ptr<ir::Phi> LoopInterchangeImpl::outer_indvar = nullptr;
std::shared_ptr<ir::ICmp> LoopInterchangeImpl::outer_indvar_cmp = nullptr;
std::shared_ptr<ir::Instruction> LoopInterchangeImpl::outer_inc = nullptr;
std::shared_ptr<ir::Phi> LoopInterchangeImpl::inner_indvar = nullptr;
std::shared_ptr<ir::ICmp> LoopInterchangeImpl::inner_indvar_cmp = nullptr;
std::shared_ptr<ir::Instruction> LoopInterchangeImpl::inner_inc = nullptr;
bool LoopInterchangeImpl::is_complex = false;
int LoopInterchangeImpl::outer_cost = 0;
int LoopInterchangeImpl::inner_cost = 0;
std::shared_ptr<ir::Instruction> LoopInterchangeImpl::only_sum_add = nullptr;
std::shared_ptr<ir::Value> LoopInterchangeImpl::load_val = nullptr;
std::shared_ptr<ir::Value> LoopInterchangeImpl::addr_val = nullptr;

bool LoopInterchange::run(ir::Module *module) {
    logger::INFO("Running LoopInterchange...");
    std::cout << module->to_string() << std::endl;
    bool modified = false;

    for (const auto &func : module->get_functions_ref()) {
        if (ir::Function::is_lib(func)) continue;
        modified |= LoopInterchangeImpl::run_on_func(func, module);
    }
    std::cout << "--------------------------------" << std::endl;
    std::cout << module->to_string() << std::endl;
    return modified;
}

bool LoopInterchangeImpl::run_on_func(std::shared_ptr<ir::Function> function, ir::Module *module) {
    bool modified = false;
    bool func_modified = false;

    do {
        func_modified = false;
        scev_info = &module->opt_info.scev_info;

        for (auto it = function->opt_info.loop_forest.begin(); it != function->opt_info.loop_forest.end(); ++it) {
            func_modified |= try_interchange_loop(*it);
        }
        modified |= func_modified;
    } while (func_modified);

    return modified;
}

std::shared_ptr<ir::BasicBlock> LoopInterchangeImpl::get_single_exit(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    if (loop->exits.size() != 1) return nullptr;
    return *loop->exits.begin();
}

std::shared_ptr<ir::BasicBlock> LoopInterchangeImpl::get_latch(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    if (loop->latches.size() != 1) return nullptr;
    return *loop->latches.begin();
}

std::shared_ptr<ir::BasicBlock> LoopInterchangeImpl::get_body_entry(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    // Find the first basic block in loop body (after header)
    for (const auto &block : loop->blocks) {
        if (block != loop->header) {
            bool is_entry = false;
            for (const auto &pred_weak : block->opt_info.predecessors) {
                auto pred = pred_weak.lock();
                if (pred == loop->header) {
                    is_entry = true;
                    break;
                }
            }
            if (is_entry) return block;
        }
    }
    return nullptr;
}

std::shared_ptr<ir::BasicBlock> LoopInterchangeImpl::find_simple_exit(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    // Prefer an exit whose unique predecessor is the loop header
    for (const auto &exit : loop->exits) {
        if (exit->opt_info.predecessors.size() == 1 && exit->opt_info.predecessors[0].lock() == loop->header) {
            return exit;
        }
    }
    // Fallback: any exit dominated by header and with single predecessor
    for (const auto &exit : loop->exits) {
        if (exit->opt_info.predecessors.size() == 1 && loop->header->opt_info.dominates(exit)) {
            return exit;
        }
    }
    return nullptr;
}

bool LoopInterchangeImpl::can_transform(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    // Reset static variables to avoid interference between calls
    outer_indvar = nullptr;
    outer_indvar_cmp = nullptr;
    outer_inc = nullptr;
    inner_indvar = nullptr;
    inner_indvar_cmp = nullptr;
    inner_inc = nullptr;
    only_sum_add = nullptr;
    load_val = nullptr;
    addr_val = nullptr;
    is_complex = false;
    outer_cost = 0;
    inner_cost = 0;

    std::cout << "[LI] checking loop header=" << (loop->header ? loop->header->get_name() : std::string("<null>"))
              << std::endl;
    // Check if loop has exactly one child
    if (loop->children.size() != 1) {
        std::cout << "[LI] reject: children.size()=" << loop->children.size() << std::endl;
        return false;
    }
    auto child = loop->children[0];

    // Check exits (relax: select a simple exit)
    auto outer_exit = find_simple_exit(loop);
    auto inner_exit = find_simple_exit(child);
    if (!outer_exit || !inner_exit) {
        std::cout << "[LI] reject: simple exit not found. outer exits size=" << loop->exits.size()
                  << ", inner exits size=" << child->exits.size() << std::endl;
        return false;
    }

    // Check exit conditions
    if (outer_exit->opt_info.predecessors.size() != 1) {
        std::cout << "[LI] reject: outer_exit preds=" << outer_exit->opt_info.predecessors.size() << std::endl;
        return false;
    }
    if (inner_exit->opt_info.predecessors.size() != 1) {
        std::cout << "[LI] reject: inner_exit preds=" << inner_exit->opt_info.predecessors.size() << std::endl;
        return false;
    }

    auto outer_pred = outer_exit->opt_info.predecessors[0].lock();
    auto inner_pred = inner_exit->opt_info.predecessors[0].lock();
    if (outer_pred != loop->header || inner_pred != child->header) {
        std::cout << "[LI] reject: outer_pred==header?=" << (outer_pred == loop->header)
                  << ", inner_pred==child_header?=" << (inner_pred == child->header) << std::endl;
        return false;
    }

    // Analyze outer loop terminator
    auto outer_terminator = loop->header->tail_instruction();
    auto outer_br = std::dynamic_pointer_cast<ir::Br>(outer_terminator);
    if (!outer_br || !outer_br->is_cond_branch()) {
        std::cout << "[LI] reject: outer terminator not conditional branch" << std::endl;
        return false;
    }

    auto outer_cond = outer_br->get_operands_ref()[0];
    auto outer_icmp = std::dynamic_pointer_cast<ir::ICmp>(outer_cond);
    if (!outer_icmp) return false;

    // Check if outer loop defines one operand and has SCEV info
    auto op1 = outer_icmp->get_operands_ref()[0];
    auto op2 = outer_icmp->get_operands_ref()[1];
    if (!loop->defined(op1) && loop->defined(op2)) {
        std::swap(op1, op2);
    }
    if (!scev_info->contains(op1) || !std::dynamic_pointer_cast<ir::Instruction>(op1)) {
        std::cout << "[LI] reject: outer indvar no scev or not instruction" << std::endl;
        return false;
    }

    outer_indvar_cmp = outer_icmp;
    outer_indvar = std::dynamic_pointer_cast<ir::Phi>(op1);
    if (!outer_indvar) return false;

    auto outer_latch = get_latch(loop);
    if (!outer_latch) {
        std::cout << "[LI] reject: outer latch null" << std::endl;
        return false;
    }
    outer_inc = std::dynamic_pointer_cast<ir::Instruction>(util::get_phi_value(outer_indvar, outer_latch));
    if (!outer_inc) {
        std::cout << "[LI] reject: outer inc null" << std::endl;
        return false;
    }

    // Analyze inner loop terminator
    auto inner_terminator = child->header->tail_instruction();
    auto inner_br = std::dynamic_pointer_cast<ir::Br>(inner_terminator);
    if (!inner_br || !inner_br->is_cond_branch()) {
        std::cout << "[LI] reject: inner terminator not conditional branch" << std::endl;
        return false;
    }

    auto inner_cond = inner_br->get_operands_ref()[0];
    auto inner_icmp = std::dynamic_pointer_cast<ir::ICmp>(inner_cond);
    if (!inner_icmp) return false;

    // Check if inner loop defines one operand and has SCEV info
    auto inner_op1 = inner_icmp->get_operands_ref()[0];
    auto inner_op2 = inner_icmp->get_operands_ref()[1];
    if (!child->defined(inner_op1) && child->defined(inner_op2)) {
        std::swap(inner_op1, inner_op2);
    }
    if (!scev_info->contains(inner_op1) || !std::dynamic_pointer_cast<ir::Instruction>(inner_op1)) {
        std::cout << "[LI] reject: inner indvar no scev or not instruction" << std::endl;
        return false;
    }

    inner_indvar_cmp = inner_icmp;
    inner_indvar = std::dynamic_pointer_cast<ir::Phi>(inner_op1);
    if (!inner_indvar) return false;

    auto inner_latch = get_latch(child);
    if (!inner_latch) {
        std::cout << "[LI] reject: inner latch null" << std::endl;
        return false;
    }
    inner_inc = std::dynamic_pointer_cast<ir::Instruction>(util::get_phi_value(inner_indvar, inner_latch));
    if (!inner_inc) {
        std::cout << "[LI] reject: inner inc null" << std::endl;
        return false;
    }

    // Check that inner exit is outer latch
    if (inner_exit != outer_latch) {
        std::cout << "[LI] reject: inner_exit!=outer_latch (" << inner_exit->get_name() << " vs "
                  << outer_latch->get_name() << ")" << std::endl;
        return false;
    }

    // Cost analysis for memory accesses
    is_complex = false;
    outer_cost = 0;
    inner_cost = 0;
    std::unordered_map<std::shared_ptr<ir::Value>, int> load_store_map;

    for (const auto &block : loop->all_blocks()) {
        for (const auto &inst : block->get_instructions()) {
            if (std::dynamic_pointer_cast<ir::Ret>(inst) || std::dynamic_pointer_cast<ir::Br>(inst)) {
                continue;
            }

            if (auto load = std::dynamic_pointer_cast<ir::Load>(inst)) {
                auto ptr = load->addr();
                if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(ptr)) {
                    auto indexes = gep->get_indexes();
                    for (size_t k = 0; k < indexes.size(); ++k) {
                        int weight = static_cast<int>(indexes.size() - 1 - k);
                        dfs_eval(indexes[k], weight, loop);
                    }
                }
                if (is_complex) return false;
            } else if (auto store = std::dynamic_pointer_cast<ir::Store>(inst)) {
                auto ptr = store->addr();
                if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(ptr)) {
                    auto indexes = gep->get_indexes();
                    for (size_t k = 0; k < indexes.size(); ++k) {
                        int weight = static_cast<int>(indexes.size() - 1 - k);
                        dfs_eval(indexes[k], weight, loop);
                    }
                }
                if (is_complex) return false;
            } else if (auto call = std::dynamic_pointer_cast<ir::Call>(inst)) {
                // Call instructions may have side effects
                return false;
            }
        }
    }

    // Inner cost should be higher than outer cost for beneficial interchange
    std::cout << "[LI] costs: outer=" << outer_cost << ", inner=" << inner_cost << std::endl;
    if (inner_cost <= outer_cost) {
        std::cout << "[LI] reject: inner_cost<=outer_cost" << std::endl;
        return false;
    }

    // Check for perfect nesting structure
    if (!down_outer_inst(loop, child)) {
        std::cout << "[LI] reject: down_outer_inst failed" << std::endl;
        return false;
    }
    std::cout << "[LI] down_outer_inst ok" << std::endl;
    // Optional: try to embed outer instructions when applicable; ignore failure
    if (embed_outer_inst(loop, child)) {
        std::cout << "[LI] embed_outer_inst ok" << std::endl;
    } else {
        std::cout << "[LI] embed_outer_inst skipped/failed (ignored)" << std::endl;
    }

    // Check outer body entry
    auto outer_body_entry = get_body_entry(loop);
    if (outer_body_entry && outer_body_entry != child->header) {
        for (const auto &inst : outer_body_entry->get_instructions()) {
            if (std::dynamic_pointer_cast<ir::Ret>(inst) || std::dynamic_pointer_cast<ir::Br>(inst)) {
                break;
            }
            std::cout << "[LI] reject: outer body entry has non-terminator inst before child header" << std::endl;
            return false;  // Should not have instructions other than branch
        }
    }

    return true;
}

void LoopInterchangeImpl::dfs_eval(std::shared_ptr<ir::Value> val,
                                   int cost,
                                   std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    if (is_complex) return;
    if (!loop->defined(val)) return;

    if (auto add = std::dynamic_pointer_cast<ir::Add>(val)) {
        dfs_eval(add->get_operands_ref()[0], cost, loop);
        dfs_eval(add->get_operands_ref()[1], cost, loop);
    } else if (auto mul = std::dynamic_pointer_cast<ir::Mul>(val)) {
        dfs_eval(mul->get_operands_ref()[0], cost + 1, loop);
        dfs_eval(mul->get_operands_ref()[1], cost + 1, loop);
    } else if (auto phi = std::dynamic_pointer_cast<ir::Phi>(val)) {
        if (phi == outer_indvar) {
            outer_cost += cost;
        } else if (phi == inner_indvar) {
            inner_cost += cost;
        } else if (!scev_info->contains(phi)) {
            is_complex = true;
        }
    } else {
        is_complex = true;
    }
}

bool LoopInterchangeImpl::down_outer_inst(std::shared_ptr<ir::opt_support::LoopInfo> father,
                                          std::shared_ptr<ir::opt_support::LoopInfo> child) {
    auto outer_body_entry = get_body_entry(father);
    auto inner_body_entry = get_body_entry(child);

    if (!outer_body_entry || !inner_body_entry) return true;
    if (outer_body_entry->opt_info.predecessors.size() != 1) return false;
    if (inner_body_entry->opt_info.predecessors.size() != 1) return false;

    if (outer_body_entry != child->header) {
        if (outer_body_entry->opt_info.successors.size() != 1) return false;
        auto succ = outer_body_entry->opt_info.successors[0].lock();
        if (succ != child->header) return false;

        // Move instructions that don't affect child header
        auto first_inst = inner_body_entry->get_instructions().front();
        auto outer_instructions = outer_body_entry->get_instructions();

        for (const auto &inst : outer_instructions) {
            if (std::dynamic_pointer_cast<ir::Ret>(inst) || std::dynamic_pointer_cast<ir::Br>(inst)) {
                break;
            }

            // Check side effects
            if (std::dynamic_pointer_cast<ir::Call>(inst) || std::dynamic_pointer_cast<ir::Store>(inst)) {
                return false;
            }

            bool not_move = false;
            for (const auto &weak_user : inst->get_users_ref()) {
                if (auto user_inst = std::dynamic_pointer_cast<ir::Instruction>(weak_user.lock())) {
                    if (user_inst->get_parent_block().lock() == child->header) {
                        not_move = true;
                        break;
                    }
                }
            }
            if (not_move) continue;

            // Move instruction
            util::remove_instruction_from_parent_basic_block(inst);
            util::add_instruction_before(inst, first_inst);
        }
    }

    return true;
}

bool LoopInterchangeImpl::embed_outer_inst(std::shared_ptr<ir::opt_support::LoopInfo> father,
                                           std::shared_ptr<ir::opt_support::LoopInfo> child) {
    auto exit_block = get_single_exit(child);
    if (!exit_block) return false;

    auto phi_instructions = util::get_phis(exit_block);
    for (const auto &phi : phi_instructions) {
        if (phi->is_lcssa) {
            addr_val = nullptr;
            load_val = nullptr;

            auto header_value = util::get_phi_value(phi, child->header);
            if (!is_only_sum(header_value, child)) return false;

            if (phi->get_users_ref().size() > 1) return false;

            auto user = phi->get_users_ref()[0].lock();
            auto store_inst = std::dynamic_pointer_cast<ir::Store>(user);
            if (!store_inst || store_inst->val() != phi) return false;

            if (addr_val && store_inst->addr() != addr_val) return false;

            std::vector<std::shared_ptr<ir::Instruction>> inst_list;
            if (!collect_operands(father, exit_block, store_inst->addr(), inst_list)) {
                return false;
            }

            std::reverse(inst_list.begin(), inst_list.end());
            for (const auto &inst : inst_list) {
                util::remove_instruction_from_parent_basic_block(inst);
                util::add_instruction_before(inst, only_sum_add);
            }

            if (load_val) {
                auto load_inst = std::dynamic_pointer_cast<ir::Load>(load_val);
                if (load_inst) {
                    util::remove_instruction(load_inst);
                }
            }

            auto new_load =
                ir::Load::create(only_sum_add->get_parent_block().lock(), store_inst->addr(), gen_local_var_name());
            util::add_instruction_before(new_load, only_sum_add);
            util::substitute_operand(only_sum_add, header_value, new_load);

            util::remove_instruction_from_parent_basic_block(store_inst);
            util::add_instruction_before(store_inst, only_sum_add);
            util::substitute_operand(store_inst, phi, only_sum_add);

            util::remove_instruction(phi);
        } else {
            return false;
        }
    }

    return true;
}

bool LoopInterchangeImpl::is_only_sum(std::shared_ptr<ir::Value> inst,
                                      std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    auto phi = std::dynamic_pointer_cast<ir::Phi>(inst);
    if (!phi) return false;

    auto init_val = util::get_phi_value(phi, loop->pre_header);
    auto zero_const = std::dynamic_pointer_cast<ir::ConstantInt>(init_val);
    if (!zero_const || !zero_const->is_zero()) {
        auto load_inst = std::dynamic_pointer_cast<ir::Load>(init_val);
        if (load_inst) {
            load_val = load_inst;
            addr_val = load_inst->addr();
        } else {
            return false;
        }
    }

    if (phi->get_users_ref().size() > 2) return false;

    auto latch = get_latch(loop);
    auto latch_val = util::get_phi_value(phi, latch);

    if (auto add_inst = std::dynamic_pointer_cast<ir::Add>(latch_val)) {
        auto op1 = add_inst->get_operands_ref()[0];
        auto op2 = add_inst->get_operands_ref()[1];
        if (op1 != phi && op2 != phi) return false;
        only_sum_add = add_inst;
    } else if (auto sub_inst = std::dynamic_pointer_cast<ir::Sub>(latch_val)) {
        auto op1 = sub_inst->get_operands_ref()[0];
        if (op1 != phi) return false;
        only_sum_add = sub_inst;
    } else {
        return false;
    }

    return true;
}

bool LoopInterchangeImpl::collect_operands(std::shared_ptr<ir::opt_support::LoopInfo> loop,
                                           std::shared_ptr<ir::BasicBlock> block,
                                           std::shared_ptr<ir::Value> val,
                                           std::vector<std::shared_ptr<ir::Instruction>> &ret) {
    if (!loop->defined(val)) return true;

    if (auto inst = std::dynamic_pointer_cast<ir::Instruction>(val)) {
        if (inst->get_parent_block().lock() == block) {
            if (auto phi = std::dynamic_pointer_cast<ir::Phi>(inst)) {
                return phi->is_lcssa;
            }

            ret.push_back(inst);
            for (const auto &operand : inst->get_operands_ref()) {
                if (!collect_operands(loop, block, operand, ret)) {
                    return false;
                }
            }
        }
    }

    return true;
}

bool LoopInterchangeImpl::try_interchange_loop(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    bool modified = false;

    // Process children first
    for (const auto &child : loop->children) {
        modified |= try_interchange_loop(child);
    }

    if (!can_transform(loop)) return modified;

    auto child = loop->children[0];

    // Save original parent for later use
    auto original_parent = loop->parent.lock();

    // Remove loop invariant phis
    auto phi_instructions = util::get_phis(loop->header);
    for (const auto &phi : phi_instructions) {
        auto latch = get_latch(loop);
        auto latch_val = util::get_phi_value(phi, latch);
        if (latch_val == phi) {
            auto pre_header_val = util::get_phi_value(phi, loop->pre_header);
            util::replace_all_uses_with(phi, pre_header_val);
            util::remove_instruction(phi);
        }
    }

    // Perform the interchange
    // Save all phi values before moving any instructions
    auto outer_pre_val = util::get_phi_value(outer_indvar, loop->pre_header);
    auto outer_latch_val = util::get_phi_value(outer_indvar, get_latch(loop));
    auto inner_pre_val = util::get_phi_value(inner_indvar, child->pre_header);
    auto inner_latch_val = util::get_phi_value(inner_indvar, get_latch(child));

    // Clear all phi operands to ensure clean state
    util::remove_all_operands(outer_indvar);
    util::remove_all_operands(inner_indvar);

    // Move outer induction variable to inner header
    util::remove_instruction_from_parent_basic_block(outer_indvar);
    child->header->add_instruction(child->header->get_instructions_ref().begin(), outer_indvar);

    // Move inner induction variable to outer header
    util::remove_instruction_from_parent_basic_block(inner_indvar);
    loop->header->add_instruction(loop->header->get_instructions_ref().begin(), inner_indvar);

    // Recreate phi operands with correct block references after interchange
    // Verify all values and blocks are valid before adding
    if (outer_pre_val && child->pre_header) {
        util::add_incoming(outer_indvar, child->pre_header, outer_pre_val);
    } else {
        std::cout << "[LI] Warning: Invalid outer_pre_val or child->pre_header" << std::endl;
    }

    if (outer_latch_val && get_latch(child)) {
        util::add_incoming(outer_indvar, get_latch(child), outer_latch_val);
    } else {
        std::cout << "[LI] Warning: Invalid outer_latch_val or child latch" << std::endl;
    }

    if (inner_pre_val && loop->pre_header) {
        util::add_incoming(inner_indvar, loop->pre_header, inner_pre_val);
    } else {
        std::cout << "[LI] Warning: Invalid inner_pre_val or loop->pre_header" << std::endl;
    }

    if (inner_latch_val && get_latch(loop)) {
        util::add_incoming(inner_indvar, get_latch(loop), inner_latch_val);
    } else {
        std::cout << "[LI] Warning: Invalid inner_latch_val or loop latch" << std::endl;
    }

    // Update loop structure: swap the loop hierarchy

    // Save grandchildren and update their parent
    auto grandchildren = child->children;
    for (const auto &grandchild : grandchildren) {
        grandchild->parent = loop;
    }

    // Update parent's children list if it exists
    if (original_parent) {
        auto &parent_children = original_parent->children;
        auto it = std::find(parent_children.begin(), parent_children.end(), loop);
        if (it != parent_children.end()) {
            *it = child;  // Replace loop with child in parent's children list
        }
    }

    // Set up new hierarchy: child becomes outer, loop becomes inner
    child->children.clear();
    child->children.push_back(loop);
    child->parent = original_parent;

    loop->children = grandchildren;
    loop->parent = child;

    // Update depth
    std::swap(loop->depth, child->depth);

    // Move increment instructions
    util::remove_instruction_from_parent_basic_block(outer_inc);
    auto child_latch_term = get_latch(child)->tail_instruction();
    util::add_instruction_before(outer_inc, child_latch_term);

    util::remove_instruction_from_parent_basic_block(inner_inc);
    auto outer_latch_term = get_latch(loop)->tail_instruction();
    util::add_instruction_before(inner_inc, outer_latch_term);

    // CRITICAL: Swap the actual control flow structure
    // Save original terminators
    auto outer_terminator = loop->header->tail_instruction();
    auto inner_terminator = child->header->tail_instruction();

    // Move comparison instructions to correct headers
    util::remove_instruction_from_parent_basic_block(outer_indvar_cmp);
    util::add_instruction_before(outer_indvar_cmp, inner_terminator);

    util::remove_instruction_from_parent_basic_block(inner_indvar_cmp);
    util::add_instruction_before(inner_indvar_cmp, outer_terminator);

    // Swap the terminator conditions to complete the interchange
    util::substitute_operand(outer_terminator, outer_indvar_cmp, inner_indvar_cmp);
    util::substitute_operand(inner_terminator, inner_indvar_cmp, outer_indvar_cmp);

    // If this was a top-level loop, update the function's loop forest
    auto function = loop->header->get_parent_func().lock();
    if (function && !original_parent) {
        // This was a top-level loop, update the loop forest
        for (auto it = function->opt_info.loop_forest.begin(); it != function->opt_info.loop_forest.end(); ++it) {
            if (*it == loop) {
                *it = child;
                break;
            }
        }
    }

    // Fix any other phi instructions that might have stale block references
    fix_phi_operands_after_interchange(loop, child);

    // Ensure all static variables are reset to avoid interference
    outer_indvar = nullptr;
    outer_indvar_cmp = nullptr;
    outer_inc = nullptr;
    inner_indvar = nullptr;
    inner_indvar_cmp = nullptr;
    inner_inc = nullptr;
    only_sum_add = nullptr;
    load_val = nullptr;
    addr_val = nullptr;

    std::cout << "[LI] Successfully interchanged loops: " << loop->header->get_name() << " <-> "
              << child->header->get_name() << std::endl;

    return true;
}

void LoopInterchangeImpl::fix_phi_operands_after_interchange(
    std::shared_ptr<ir::opt_support::LoopInfo> outer_loop, std::shared_ptr<ir::opt_support::LoopInfo> /*inner_loop*/) {
    // Fix phi instructions in the entire function to handle all potential stale references
    auto function = outer_loop->header->get_parent_func().lock();
    if (!function) return;

    for (const auto &block : function->get_basic_blocks_ref()) {
        auto phi_instructions = util::get_phis(block);
        for (const auto &phi : phi_instructions) {
            // Skip induction variables as they are handled separately
            if (phi == outer_indvar || phi == inner_indvar) continue;

            // Get current operands
            auto &operands = phi->get_operands_ref();
            bool has_null_operand = false;

            // Check for null operands (this is the root cause of the crash)
            for (size_t i = 0; i < operands.size(); ++i) {
                if (!operands[i]) {
                    has_null_operand = true;
                    std::cout << "[LI] Found null operand at index " << i << " in phi " << phi->get_name()
                              << " in block " << block->get_name() << std::endl;
                    break;
                }

                // For block operands (odd indices), check if they're null or point to invalid blocks
                if (i % 2 == 1) {
                    auto block_operand = std::dynamic_pointer_cast<ir::BasicBlock>(operands[i]);
                    if (!block_operand) {
                        has_null_operand = true;
                        std::cout << "[LI] Found null block operand at index " << i << " in phi " << phi->get_name()
                                  << std::endl;
                        break;
                    }
                }
            }

            if (has_null_operand) {
                // Extract valid (value, block) pairs
                std::vector<std::pair<std::shared_ptr<ir::Value>, std::shared_ptr<ir::BasicBlock>>> valid_entries;

                for (size_t i = 0; i + 1 < operands.size(); i += 2) {
                    auto value = operands[i];
                    auto block_operand = std::dynamic_pointer_cast<ir::BasicBlock>(operands[i + 1]);

                    if (value && block_operand) {
                        // Verify this block is still a valid predecessor
                        bool is_valid_pred = false;
                        for (const auto &pred_weak : block->opt_info.predecessors) {
                            if (pred_weak.lock() == block_operand) {
                                is_valid_pred = true;
                                break;
                            }
                        }

                        if (is_valid_pred) {
                            valid_entries.emplace_back(value, block_operand);
                        }
                    }
                }

                // Clear and rebuild phi with valid operands only
                util::remove_all_operands(phi);
                for (const auto &[value, block_ref] : valid_entries) {
                    util::add_incoming(phi, block_ref, value);
                }
            }
        }
    }
}

}  // namespace opt::pass
