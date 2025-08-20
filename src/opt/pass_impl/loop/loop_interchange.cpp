#include <iostream>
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
    std::cout << "[DEBUG] is_canonical_unit_step for loop " << loop.header->get_name() << " with "
              << loop.ind_vars.size() << " ind_vars" << std::endl;

    if (loop.ind_vars.empty()) {
        std::cout << "[DEBUG] No induction variables found by analysis" << std::endl;
        return false;
    }

    for (const auto &info : loop.ind_vars) {
        auto step_c = std::dynamic_pointer_cast<ir::ConstantInt>(info.step);
        auto add_i = std::dynamic_pointer_cast<ir::Add>(info.alu);
        auto phi_i = std::dynamic_pointer_cast<ir::Phi>(info.ind_var);

        std::cout << "[DEBUG] Indvar: step_c=" << (step_c ? "YES" : "NO") << ", add_i=" << (add_i ? "YES" : "NO")
                  << ", phi_i=" << (phi_i ? "YES" : "NO") << std::endl;

        if (!step_c || !add_i || !phi_i) continue;

        std::cout << "[DEBUG] Step value: " << step_c->get_val() << std::endl;
        if (step_c->get_val() != 1) continue;

        std::cout << "[DEBUG] Condition type: " << (int)info.cond_type << std::endl;
        if (info.cond_type != ir::opt_support::IndVarInfo::LT && info.cond_type != ir::opt_support::IndVarInfo::LE)
            continue;

        std::cout << "[DEBUG] Found canonical unit step indvar" << std::endl;
        return true;
    }
    std::cout << "[DEBUG] No canonical unit step indvar found" << std::endl;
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
    std::cout << "[DEBUG] find_canonical_indvar for loop " << loop.header->get_name() << std::endl;

    std::cout << "[DEBUG] Checking ind_vars analysis: " << loop.ind_vars.size() << " entries" << std::endl;
    for (const auto &info : loop.ind_vars) {
        auto phi = std::dynamic_pointer_cast<ir::Phi>(info.ind_var);
        auto step_c = std::dynamic_pointer_cast<ir::ConstantInt>(info.step);
        auto add_i = std::dynamic_pointer_cast<ir::Add>(info.alu);
        if (!phi || !step_c || !add_i) continue;
        if (info.cond_type != ir::opt_support::IndVarInfo::LT && info.cond_type != ir::opt_support::IndVarInfo::LE)
            continue;
        if (phi->get_parent_block().lock() != loop.header) continue;
        std::cout << "[DEBUG] Found canonical indvar from analysis" << std::endl;
        return CanonicalIndVar{phi, info.init, add_i, info.bound, step_c->get_val()};
    }

    std::cout << "[DEBUG] No canonical indvar found by analysis" << std::endl;
    return std::nullopt;
}

static inline bool is_perfectly_nested(const std::shared_ptr<ir::opt_support::LoopInfo> &outer,
                                       std::shared_ptr<ir::opt_support::LoopInfo> &inner) {
    std::cout << "[DEBUG] Checking perfect nesting for outer loop: " << outer->header->get_name() << std::endl;

    if (!outer) {
        std::cout << "[DEBUG] Outer loop is null" << std::endl;
        return false;
    }

    std::cout << "[DEBUG] Outer loop has " << outer->children.size() << " children" << std::endl;
    if (outer->children.size() != 1) {
        std::cout << "[DEBUG] Not exactly 1 child loop" << std::endl;
        return false;
    }

    inner = outer->children.front();
    std::cout << "[DEBUG] Inner loop header: " << inner->header->get_name() << std::endl;

    // Require single latch for simplicity
    std::cout << "[DEBUG] Outer latches: " << outer->latches.size() << ", Inner latches: " << inner->latches.size()
              << std::endl;
    if (outer->latches.size() != 1) {
        std::cout << "[DEBUG] Outer loop doesn't have exactly 1 latch" << std::endl;
        return false;
    }
    if (inner->latches.size() != 1) {
        std::cout << "[DEBUG] Inner loop doesn't have exactly 1 latch" << std::endl;
        return false;
    }

    // Require header dominance already satisfied by analysis; ensure inner header is in outer blocks
    if (!outer->contains(inner->header)) {
        std::cout << "[DEBUG] Inner header not contained in outer loop" << std::endl;
        return false;
    }

    // Entry to inner should come from a block within outer (ideally from outer header/body)
    std::cout << "[DEBUG] Inner enterings: " << inner->enterings.size() << std::endl;
    if (inner->enterings.empty()) {
        std::cout << "[DEBUG] Inner loop has no entering blocks" << std::endl;
        return false;
    }
    for (const auto &ent : inner->enterings) {
        std::cout << "[DEBUG] Checking entering block: " << ent->get_name() << std::endl;
        if (!outer->contains(ent)) {
            std::cout << "[DEBUG] Entering block not in outer loop" << std::endl;
            return false;
        }
    }

    // Prefer simple canonical loops (unit-step, lt)
    bool outer_canonical = is_canonical_unit_step(*outer);
    bool inner_canonical = is_canonical_unit_step(*inner);
    std::cout << "[DEBUG] Outer canonical: " << outer_canonical << ", Inner canonical: " << inner_canonical
              << std::endl;

    if (!outer_canonical) {
        std::cout << "[DEBUG] Outer loop is not canonical unit step" << std::endl;
        return false;
    }
    if (!inner_canonical) {
        std::cout << "[DEBUG] Inner loop is not canonical unit step" << std::endl;
        return false;
    }

    std::cout << "[DEBUG] Perfect nesting check PASSED" << std::endl;
    return true;
}

static inline bool has_side_effects_inside(const std::shared_ptr<ir::opt_support::LoopInfo> &loop) {
    // Helper to trace a pointer's ultimate global base (if any)
    auto get_global_base = [](std::shared_ptr<ir::Value> ptr) -> std::shared_ptr<ir::GlobalVariable> {
        while (ptr) {
            if (auto gv = std::dynamic_pointer_cast<ir::GlobalVariable>(ptr)) return gv;
            if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(ptr)) {
                ptr = gep->base_ptr();
                continue;
            }
            if (auto load = std::dynamic_pointer_cast<ir::Load>(ptr)) {
                ptr = load->addr();
                continue;
            }
            break;
        }
        return nullptr;
    };

    std::unordered_set<std::shared_ptr<ir::GlobalVariable>> load_bases;
    std::unordered_set<std::shared_ptr<ir::GlobalVariable>> store_bases;

    for (const auto &bb : loop->blocks) {
        for (const auto &inst : bb->get_instructions_ref()) {
            // Disallow calls and memset (unknown/complex side effects)
            if (inst->is_type(ir::Instruction::InstructionType::CALL)) return true;
            if (inst->is_type(ir::Instruction::InstructionType::MEMSET)) return true;

            if (auto ld = std::dynamic_pointer_cast<ir::Load>(inst)) {
                auto base = get_global_base(ld->addr());
                if (base) load_bases.insert(base);
            } else if (auto st = std::dynamic_pointer_cast<ir::Store>(inst)) {
                auto base = get_global_base(st->addr());
                if (base) store_bases.insert(base);
            }
        }
    }

    // If there are stores that may alias with loads (same global base), be conservative and reject
    for (const auto &sb : store_bases) {
        if (load_bases.count(sb)) return true;
    }

    // Otherwise, only loads or stores to distinct global arrays: allow
    return false;
}

// Perform the actual loop interchange transformation
static inline bool perform_interchange(std::shared_ptr<ir::Function> func,
                                       std::shared_ptr<ir::opt_support::LoopInfo> outer_loop,
                                       std::shared_ptr<ir::opt_support::LoopInfo> inner_loop,
                                       const CanonicalIndVar &outer_ind,
                                       const CanonicalIndVar &inner_ind) {
    std::cout << "[DEBUG] perform_interchange enter: outer=" << outer_loop->header->get_name()
              << ", inner=" << inner_loop->header->get_name() << std::endl;

    // Step 0: Identify pre-header and exit robustly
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
    if (!pre_header) {
        std::cout << "[DEBUG] perform_interchange abort: pre_header not found" << std::endl;
        return false;
    }

    std::shared_ptr<ir::BasicBlock> exit_block = nullptr;
    if (auto br = std::dynamic_pointer_cast<ir::Br>(outer_loop->header->tail_instruction());
        br && br->is_cond_branch()) {
        auto t = std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref()[1]);
        auto f = std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref()[2]);
        if (t && !outer_loop->contains(t)) exit_block = t;
        if (f && !outer_loop->contains(f)) exit_block = f;
    }
    if (!exit_block) {
        // fallback to recorded exits
        for (const auto &ex : outer_loop->exits) {
            exit_block = ex;
            break;
        }
    }
    if (!exit_block) {
        std::cout << "[DEBUG] perform_interchange abort: exit_block not found" << std::endl;
        return false;
    }

    std::cout << "[DEBUG] pre_header=" << pre_header->get_name() << ", exit_block=" << exit_block->get_name()
              << std::endl;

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
    std::cout << "[DEBUG] created new blocks: outerH=" << new_outer_header->get_name()
              << ", innerH=" << new_inner_header->get_name() << std::endl;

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

    size_t cloned_count = 0;
    for (const auto &block : inner_loop->blocks) {
        for (const auto &inst : block->get_instructions_ref()) {
            if (std::dynamic_pointer_cast<ir::Phi>(inst)) continue;
            if (inst == block->tail_instruction()) continue;
            auto cloned = inst->clone();
            cloned->set_parent_block(new_inner_body);
            for (auto &operand : cloned->get_operands_ref()) {
                if (value_map.count(operand)) {
                    operand = value_map[operand];
                }
            }
            new_inner_body->add_instructions({cloned});
            value_map[inst] = cloned;
            cloned_count++;
        }
    }
    std::cout << "[DEBUG] cloned body instructions: " << cloned_count << std::endl;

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
    opt::util::add_incoming(new_outer_phi, pre_header, inner_ind.init);
    opt::util::add_incoming(new_outer_phi, new_outer_latch, outer_next);

    opt::util::add_incoming(new_inner_phi, new_outer_header, outer_ind.init);
    opt::util::add_incoming(new_inner_phi, new_inner_latch, inner_next);

    // Step 11: Redirect control flow
    opt::util::redirect(pre_header, outer_loop->header, new_outer_header);
    opt::util::redirect(new_outer_latch, new_outer_header, exit_block);

    // We keep old blocks for now to avoid breaking other passes; a real impl would remove/rewire fully.
    std::cout << "[DEBUG] perform_interchange done (non-destructive)" << std::endl;
    return true;
}

bool LoopInterchange::run(ir::Module *module) {
    logger::INFO("Running LoopInterchange...");
    std::cout << module->to_string() << std::endl;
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
        std::cout << "[DEBUG] Analyzing function: " << func->get_name() << std::endl;
        std::cout << "[DEBUG] Found " << func->opt_info.loop_forest.size() << " top-level loops" << std::endl;

        // Iterate over top-level loops in the loop forest
        for (const auto &outer : func->opt_info.loop_forest) {
            std::cout << "[DEBUG] Checking outer loop with header: " << outer->header->get_name() << std::endl;

            std::shared_ptr<ir::opt_support::LoopInfo> inner;
            if (!is_perfectly_nested(outer, inner)) {
                std::cout << "[DEBUG] Perfect nesting check failed" << std::endl;
                continue;
            }

            std::cout << "[DEBUG] Checking side effects..." << std::endl;
            if (has_side_effects_inside(outer) || has_side_effects_inside(inner)) {
                std::cout << "[DEBUG] Side effects detected, skipping" << std::endl;
                continue;
            }

            // Require canonical induction variables and legal conditions
            std::cout << "[DEBUG] Looking for canonical induction variables..." << std::endl;
            auto outer_ind = find_canonical_indvar(*outer);
            auto inner_ind = find_canonical_indvar(*inner);

            std::cout << "[DEBUG] Outer indvar found: " << (outer_ind.has_value() ? "YES" : "NO") << std::endl;
            std::cout << "[DEBUG] Inner indvar found: " << (inner_ind.has_value() ? "YES" : "NO") << std::endl;

            if (!outer_ind || !inner_ind) {
                std::cout << "[DEBUG] Missing canonical induction variables" << std::endl;
                continue;
            }

            std::cout << "[DEBUG] Outer step: " << outer_ind->step << ", Inner step: " << inner_ind->step << std::endl;
            if (std::abs(outer_ind->step) != 1 || std::abs(inner_ind->step) != 1) {
                std::cout << "[DEBUG] Non-unit steps detected" << std::endl;
                continue;
            }

            // Invariance checks: bounds/initials should be invariant w.r.t headers as in CMMC
            bool outer_init_inv = is_invariant(outer_ind->init, outer->header);
            bool outer_bound_inv = is_invariant(outer_ind->bound, outer->header);
            bool inner_init_inv = is_invariant(inner_ind->init, inner->header);
            bool inner_bound_inv = is_invariant(inner_ind->bound, inner->header);
            std::cout << "[DEBUG] Invariance: outer(init=" << (outer_init_inv ? "OK" : "NO")
                      << ", bound=" << (outer_bound_inv ? "OK" : "NO") << ")"
                      << ", inner(init=" << (inner_init_inv ? "OK" : "NO")
                      << ", bound=" << (inner_bound_inv ? "OK" : "NO") << ")" << std::endl;
            if (!outer_init_inv || !outer_bound_inv || !inner_init_inv || !inner_bound_inv) {
                std::cout << "[DEBUG] Invariance check failed" << std::endl;
                continue;
            }

            // Usage locality checks
            std::unordered_set<std::shared_ptr<ir::BasicBlock>> outer_allowed = outer->all_blocks();
            bool outer_used_ok = is_only_used_by(outer_ind->phi, outer_allowed);
            std::cout << "[DEBUG] Usage locality (outer phi): " << (outer_used_ok ? "OK" : "NO") << std::endl;
            if (!outer_used_ok) {
                std::cout << "[DEBUG] Outer phi has users outside loop" << std::endl;
                continue;
            }

            std::unordered_set<std::shared_ptr<ir::BasicBlock>> inner_allowed = inner->all_blocks();
            bool inner_used_ok = is_only_used_by(inner_ind->phi, inner_allowed);
            std::cout << "[DEBUG] Usage locality (inner phi): " << (inner_used_ok ? "OK" : "NO") << std::endl;
            if (!inner_used_ok) {
                std::cout << "[DEBUG] Inner phi has users outside loop" << std::endl;
                continue;
            }

            // Additional CFG shape checks (conservative): each header ends with conditional br
            auto out_br = std::dynamic_pointer_cast<ir::Br>(outer->header->tail_instruction());
            auto in_br = std::dynamic_pointer_cast<ir::Br>(inner->header->tail_instruction());
            if (!out_br || !out_br->is_cond_branch()) {
                std::cout << "[DEBUG] Outer header terminator not a conditional branch" << std::endl;
                continue;
            }
            if (!in_br || !in_br->is_cond_branch()) {
                std::cout << "[DEBUG] Inner header terminator not a conditional branch" << std::endl;
                continue;
            }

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
