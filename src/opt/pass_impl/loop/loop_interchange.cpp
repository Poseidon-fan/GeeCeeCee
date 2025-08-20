#include <memory>
#include <unordered_set>

#include "ir/instruction.hpp"
#include "ir/support.hpp"
#include "ir/value.hpp"
#include "log.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {

// NOTE:
// This pass conservatively detects safe nested loops to interchange, inspired by
// the referenced CMMC implementation. It performs legality checks only and does
// not yet rewrite CFG, prioritizing correctness.

static bool is_canonical_unit_step(const ir::opt_support::LoopInfo &loop) {
    // Check for a simple canonical indvar: init is ConstantInt, step is ConstantInt, ALU is Add
    if (loop.ind_vars.empty()) return false;
    for (const auto &info : loop.ind_vars) {
        auto step_c = std::dynamic_pointer_cast<ir::ConstantInt>(info.step);
        auto add_i = std::dynamic_pointer_cast<ir::Add>(info.alu);
        auto phi_i = std::dynamic_pointer_cast<ir::Phi>(info.ind_var);
        if (!step_c || !add_i || !phi_i) continue;
        // Prefer step = 1 as canonical
        if (step_c->get_val() != 1) continue;
        // Condition type should be a strict- or non-strict less-than
        if (info.cond_type != ir::opt_support::IndVarInfo::LT && info.cond_type != ir::opt_support::IndVarInfo::LE)
            continue;
        return true;
    }
    return false;
}

static inline std::vector<std::shared_ptr<ir::BasicBlock>> preds(const std::shared_ptr<ir::BasicBlock> &bb) {
    std::vector<std::shared_ptr<ir::BasicBlock>> v;
    for (const auto &w : bb->opt_info.predecessors)
        if (auto p = w.lock()) v.push_back(p);
    return v;
}

static inline std::vector<std::shared_ptr<ir::BasicBlock>> succs(const std::shared_ptr<ir::BasicBlock> &bb) {
    std::vector<std::shared_ptr<ir::BasicBlock>> v;
    for (const auto &w : bb->opt_info.successors)
        if (auto s = w.lock()) v.push_back(s);
    return v;
}

static inline bool is_invariant(std::shared_ptr<ir::Value> val, const std::shared_ptr<ir::BasicBlock> &header) {
    if (!val) return true;
    auto inst = std::dynamic_pointer_cast<ir::Instruction>(val);
    if (!inst) return true;  // constants/args/globals treated as invariant
    auto b = inst->get_parent_block().lock();
    if (!b) return true;
    return b != header && b->opt_info.dominates(header);
}

static inline bool is_only_used_by(std::shared_ptr<ir::Value> val,
                                   const std::unordered_set<std::shared_ptr<ir::BasicBlock>> &allowed) {
    for (const auto &wu : val->get_users_ref()) {
        auto u = wu.lock();
        if (!u) continue;
        auto ui = std::dynamic_pointer_cast<ir::Instruction>(u);
        if (!ui) continue;
        auto pb = ui->get_parent_block().lock();
        if (!pb) continue;
        if (!allowed.count(pb)) return false;
    }
    return true;
}

struct CanonicalIndVar {
    std::shared_ptr<ir::Phi> phi;
    std::shared_ptr<ir::Value> init;
    std::shared_ptr<ir::Value> next;  // phi + step
    std::shared_ptr<ir::Value> bound;
    int step;
};

static inline std::optional<CanonicalIndVar> find_canonical_indvar(const ir::opt_support::LoopInfo &loop) {
    // prefer info from analyses
    for (const auto &info : loop.ind_vars) {
        auto phi = std::dynamic_pointer_cast<ir::Phi>(info.ind_var);
        auto step_c = std::dynamic_pointer_cast<ir::ConstantInt>(info.step);
        auto add_i = std::dynamic_pointer_cast<ir::Add>(info.alu);
        if (!phi || !step_c || !add_i) continue;
        if (info.cond_type != ir::opt_support::IndVarInfo::LT) continue;
        if (phi->get_parent_block().lock() != loop.header) continue;
        return CanonicalIndVar{phi, info.init, add_i, info.bound, step_c->get_val()};
    }
    // fallback: pattern match in header
    for (const auto &phi : ::opt::util::get_phis(loop.header)) {
        if (phi->get_operands_ref().size() != 4) continue;
        std::shared_ptr<ir::Value> init = nullptr, back = nullptr;
        for (size_t i = 0; i < 4; i += 2) {
            auto from = std::dynamic_pointer_cast<ir::BasicBlock>(phi->get_operands_ref()[i + 1]);
            if (!from) continue;
            if (loop.contains(from))
                back = phi->get_operands_ref()[i];
            else
                init = phi->get_operands_ref()[i];
        }
        auto add_i = std::dynamic_pointer_cast<ir::Add>(back);
        if (!add_i) continue;
        auto &ops = add_i->get_operands_ref();
        std::shared_ptr<ir::ConstantInt> step_c;
        if (ops[0] == phi)
            step_c = std::dynamic_pointer_cast<ir::ConstantInt>(ops[1]);
        else if (ops[1] == phi)
            step_c = std::dynamic_pointer_cast<ir::ConstantInt>(ops[0]);
        else
            continue;
        if (!step_c) continue;
        auto br = std::dynamic_pointer_cast<ir::Br>(loop.header->tail_instruction());
        if (!br || !br->is_cond_branch()) continue;
        auto cmp = std::dynamic_pointer_cast<ir::ICmp>(br->get_operands_ref()[0]);
        if (!cmp || cmp->get_cmp_type() != ir::ICmp::ICmpType::SLT) continue;
        auto lhs = cmp->get_operands_ref()[0];
        auto rhs = cmp->get_operands_ref()[1];
        std::shared_ptr<ir::Value> bound = (lhs == phi ? rhs : (rhs == phi ? lhs : nullptr));
        if (!bound) continue;
        return CanonicalIndVar{phi, init, add_i, bound, step_c->get_val()};
    }
    return std::nullopt;
}

static inline bool is_perfectly_nested(const std::shared_ptr<ir::opt_support::LoopInfo> &outer,
                                       std::shared_ptr<ir::opt_support::LoopInfo> &inner) {
    if (!outer) return false;
    if (outer->children.size() != 1) return false;
    inner = outer->children.front();
    // Require single latch for simplicity
    if (outer->latches.size() != 1) return false;
    if (inner->latches.size() != 1) return false;
    // Require header dominance already satisfied by analysis; ensure inner header is in outer blocks
    if (!outer->contains(inner->header)) return false;
    // Entry to inner should come from a block within outer (ideally from outer header/body)
    if (inner->enterings.empty()) return false;
    for (const auto &ent : inner->enterings) {
        if (!outer->contains(ent)) return false;
    }
    // Prefer simple canonical loops (unit-step, lt)
    if (!is_canonical_unit_step(*outer)) return false;
    if (!is_canonical_unit_step(*inner)) return false;
    return true;
}

static inline bool has_side_effects_inside(const std::shared_ptr<ir::opt_support::LoopInfo> &loop) {
    for (const auto &bb : loop->blocks) {
        for (const auto &inst : bb->get_instructions_ref()) {
            // disallow calls and stores to be conservative
            if (inst->is_type(ir::Instruction::InstructionType::CALL)) return true;
            if (inst->is_type(ir::Instruction::InstructionType::STORE)) return true;
            // memory set as well
            if (inst->is_type(ir::Instruction::InstructionType::MEMSET)) return true;
        }
    }
    return false;
}

// Perform the actual loop interchange transformation
static inline bool perform_interchange(std::shared_ptr<ir::Function> func,
                                       std::shared_ptr<ir::opt_support::LoopInfo> outer_loop,
                                       std::shared_ptr<ir::opt_support::LoopInfo> inner_loop,
                                       const CanonicalIndVar &outer_ind,
                                       const CanonicalIndVar &inner_ind) {
    // Step 1: Create new basic blocks for the interchanged loop structure
    auto new_outer_header = std::make_shared<ir::BasicBlock>(func, gen_block_name());
    auto new_outer_latch = std::make_shared<ir::BasicBlock>(func, gen_block_name());
    auto new_inner_header = std::make_shared<ir::BasicBlock>(func, gen_block_name());
    auto new_inner_latch = std::make_shared<ir::BasicBlock>(func, gen_block_name());
    auto new_inner_body = std::make_shared<ir::BasicBlock>(func, gen_block_name());

    // Insert new blocks into function
    func->add_basic_block(func->get_basic_blocks_ref().end(), new_outer_header);
    func->add_basic_block(func->get_basic_blocks_ref().end(), new_inner_header);
    func->add_basic_block(func->get_basic_blocks_ref().end(), new_inner_body);
    func->add_basic_block(func->get_basic_blocks_ref().end(), new_inner_latch);
    func->add_basic_block(func->get_basic_blocks_ref().end(), new_outer_latch);

    // Step 2: Create new outer induction variable (was inner)
    auto new_outer_phi = ir::Phi::create(new_outer_header, {}, inner_ind.phi->get_type(), gen_local_var_name());
    new_outer_header->add_instructions({new_outer_phi});

    // Step 3: Create new inner induction variable (was outer)
    auto new_inner_phi = ir::Phi::create(new_inner_header, {}, outer_ind.phi->get_type(), gen_local_var_name());
    new_inner_header->add_instructions({new_inner_phi});

    // Step 4: Build new outer header
    auto outer_br_to_inner = ir::Br::create(new_outer_header, new_inner_header, gen_local_var_name());
    new_outer_header->add_instructions({outer_br_to_inner});

    // Step 5: Build new inner header with condition check
    auto inner_next = ir::Add::create(new_inner_header,
                                      new_inner_phi,
                                      std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), outer_ind.step),
                                      gen_local_var_name());
    auto inner_cmp =
        ir::ICmp::create(new_inner_header, ir::ICmp::ICmpType::SLT, inner_next, outer_ind.bound, gen_local_var_name());
    auto inner_br = ir::Br::create(new_inner_header, inner_cmp, new_inner_body, new_inner_latch, gen_local_var_name());
    new_inner_header->add_instructions({inner_next, inner_cmp, inner_br});

    // Step 6: Clone loop body instructions to new inner body
    std::unordered_map<std::shared_ptr<ir::Value>, std::shared_ptr<ir::Value>> value_map;
    value_map[outer_ind.phi] = new_inner_phi;
    value_map[inner_ind.phi] = new_outer_phi;

    // Clone instructions from original inner loop body (excluding phi and terminator)
    for (const auto &block : inner_loop->blocks) {
        if (block == inner_loop->header) {
            // Skip phi nodes and terminator in header
            for (const auto &inst : block->get_instructions_ref()) {
                if (std::dynamic_pointer_cast<ir::Phi>(inst) || inst == block->tail_instruction()) continue;
                if (inst == inner_ind.next) continue;  // Skip original induction update

                auto cloned = inst->clone();
                cloned->set_parent_block(new_inner_body);

                // Update operands using value map
                for (auto &operand : cloned->get_operands_ref()) {
                    if (value_map.count(operand)) {
                        operand->remove_user(cloned);
                        operand = value_map[operand];
                        operand->add_user(cloned);
                    }
                }
                new_inner_body->add_instructions({cloned});
                value_map[inst] = cloned;
            }
        } else {
            // Clone entire non-header blocks
            for (const auto &inst : block->get_instructions_ref()) {
                if (inst == block->tail_instruction()) continue;  // Handle terminators separately

                auto cloned = inst->clone();
                cloned->set_parent_block(new_inner_body);

                // Update operands using value map
                for (auto &operand : cloned->get_operands_ref()) {
                    if (value_map.count(operand)) {
                        operand->remove_user(cloned);
                        operand = value_map[operand];
                        operand->add_user(cloned);
                    }
                }
                new_inner_body->add_instructions({cloned});
                value_map[inst] = cloned;
            }
        }
    }

    // Step 7: Build new inner body terminator
    auto body_br_to_latch = ir::Br::create(new_inner_body, new_inner_latch, gen_local_var_name());
    new_inner_body->add_instructions({body_br_to_latch});

    // Step 8: Build new inner latch with outer increment
    auto outer_next = ir::Add::create(new_inner_latch,
                                      new_outer_phi,
                                      std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), inner_ind.step),
                                      gen_local_var_name());
    auto outer_cmp =
        ir::ICmp::create(new_inner_latch, ir::ICmp::ICmpType::SLT, outer_next, inner_ind.bound, gen_local_var_name());
    auto latch_br = ir::Br::create(new_inner_latch, outer_cmp, new_inner_header, new_outer_latch, gen_local_var_name());
    new_inner_latch->add_instructions({outer_next, outer_cmp, latch_br});

    // Step 9: Build new outer latch
    auto outer_latch_br = ir::Br::create(new_outer_latch, new_outer_header, gen_local_var_name());
    new_outer_latch->add_instructions({outer_latch_br});

    // Step 10: Set up phi node incoming values
    // Find original loop pre-header
    std::shared_ptr<ir::BasicBlock> pre_header = outer_loop->pre_header;
    if (!pre_header) {
        for (const auto &pred_weak : outer_loop->header->opt_info.predecessors) {
            auto pred = pred_weak.lock();
            if (pred && !outer_loop->contains(pred)) {
                pre_header = pred;
                break;
            }
        }
    }

    if (!pre_header) return false;

    // Find original exit block
    std::shared_ptr<ir::BasicBlock> exit_block = nullptr;
    for (const auto &exit : outer_loop->exits) {
        exit_block = exit;
        break;
    }
    if (!exit_block) return false;

    // Set up new outer phi (inner bounds)
    opt::util::add_incoming(new_outer_phi, pre_header, inner_ind.init);
    opt::util::add_incoming(new_outer_phi, new_outer_latch, outer_next);

    // Set up new inner phi (outer bounds)
    opt::util::add_incoming(new_inner_phi, new_outer_header, outer_ind.init);
    opt::util::add_incoming(new_inner_phi, new_inner_latch, inner_next);

    // Step 11: Redirect control flow
    // Redirect pre-header to new structure
    opt::util::redirect(pre_header, outer_loop->header, new_outer_header);

    // Redirect exit from new outer latch
    opt::util::redirect(new_outer_latch, new_outer_header, exit_block);

    // Step 12: Remove old loop blocks
    std::unordered_set<std::shared_ptr<ir::BasicBlock>> blocks_to_remove;
    for (const auto &block : outer_loop->blocks) {
        blocks_to_remove.insert(block);
    }

    // Remove blocks in reverse dependency order
    for (const auto &block : blocks_to_remove) {
        // Clear instructions first
        block->get_instructions_ref().clear();
        // Remove from function
        for (auto it = func->get_basic_blocks_ref().begin(); it != func->get_basic_blocks_ref().end(); ++it) {
            if (*it == block) {
                func->get_basic_blocks_ref().erase(it);
                break;
            }
        }
    }

    return true;
}

bool LoopInterchange::run(ir::Module *module) {
    logger::INFO("Running LoopInterchange...");
    bool modified = false;
    // Mark helpers as used for linters in translation units that might inline away code paths
    (void)&preds;
    (void)&succs;
    (void)&is_invariant;
    (void)&is_only_used_by;
    (void)&find_canonical_indvar;
    (void)&is_perfectly_nested;
    (void)&has_side_effects_inside;
    (void)&perform_interchange;
    module->for_each_func([&](auto &func) {
        // Iterate over top-level loops in the loop forest
        for (const auto &outer : func->opt_info.loop_forest) {
            std::shared_ptr<ir::opt_support::LoopInfo> inner;
            if (!is_perfectly_nested(outer, inner)) continue;
            if (has_side_effects_inside(outer) || has_side_effects_inside(inner)) continue;

            // Require canonical induction variables and legal conditions
            auto outer_ind = find_canonical_indvar(*outer);
            auto inner_ind = find_canonical_indvar(*inner);
            if (!outer_ind || !inner_ind) continue;
            if (std::abs(outer_ind->step) != 1 || std::abs(inner_ind->step) != 1) continue;

            // Invariance checks: bounds/initials should be invariant w.r.t headers as in CMMC
            if (!is_invariant(outer_ind->init, outer->header)) continue;
            if (!is_invariant(outer_ind->bound, outer->header)) continue;
            if (!is_invariant(inner_ind->init, inner->header)) continue;
            if (!is_invariant(inner_ind->bound, inner->header)) continue;

            // Usage locality checks
            std::unordered_set<std::shared_ptr<ir::BasicBlock>> outer_allowed{outer->header};
            for (auto &b : outer->blocks) outer_allowed.insert(b);
            if (!is_only_used_by(outer_ind->phi, outer_allowed)) continue;

            std::unordered_set<std::shared_ptr<ir::BasicBlock>> inner_allowed{inner->header};
            for (auto &b : inner->blocks) inner_allowed.insert(b);
            if (!is_only_used_by(inner_ind->phi, inner_allowed)) continue;

            // Additional CFG shape checks (conservative): each header ends with conditional br
            auto out_br = std::dynamic_pointer_cast<ir::Br>(outer->header->tail_instruction());
            auto in_br = std::dynamic_pointer_cast<ir::Br>(inner->header->tail_instruction());
            if (!out_br || !out_br->is_cond_branch()) continue;
            if (!in_br || !in_br->is_cond_branch()) continue;

            // Perform the actual interchange transformation
            if (perform_interchange(func, outer, inner, outer_ind.value(), inner_ind.value())) {
                logger::INFO("[LoopInterchange] successfully interchanged loops in ",
                             func->get_name(),
                             ", outer: ",
                             outer->header->get_name(),
                             ", inner: ",
                             inner->header->get_name());
                modified = true;
            }
        }
    });
    return modified;
}

}  // namespace opt::pass
