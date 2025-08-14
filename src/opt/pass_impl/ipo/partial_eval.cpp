#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/mod.hpp"
#include "ir/support.hpp"
#include "ir/value.hpp"
#include "opt/exec/interpreter.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {

// PartialEvaluate: local, expression-level partial evaluation inside a block.
// - Does not remove or reorder IO/calls with side effects.
// - Attempts to evaluate pure call sites whose arguments are constants and callee is constexpr-recursive safe.
// - Attempts to fold straight-line pure expression trees (already covered by SCCP/ConstFold; here we target calls).

// keep minimal helpers only if used

// removed unused helpers after slimming PartialEvaluate

// removed unused helpers after slimming PartialEvaluate

struct AddrSig {
    std::shared_ptr<ir::Value> base;
    std::vector<std::shared_ptr<ir::Value>> idx;
    bool operator==(const AddrSig &o) const {
        if (base != o.base) return false;
        if (idx.size() != o.idx.size()) return false;
        for (size_t i = 0; i < idx.size(); ++i)
            if (idx[i] != o.idx[i]) return false;
        return true;
    }
};
struct AddrSigHash {
    size_t operator()(const AddrSig &s) const noexcept {
        size_t h = std::hash<void *>{}(s.base.get());
        for (const auto &v : s.idx) {
            h ^= (std::hash<void *>{}(v.get()) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2));
        }
        return h;
    }
};

static std::optional<AddrSig> decompose_addr(const std::shared_ptr<ir::Value> &addr) {
    if (auto alloca_inst = std::dynamic_pointer_cast<ir::Alloca>(addr)) {
        return AddrSig{addr, {}};
    }
    if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(addr)) {
        auto base_sig = decompose_addr(gep->base_ptr());
        if (!base_sig) return std::nullopt;
        AddrSig s = *base_sig;
        auto geps = gep->get_indexes();
        s.idx.insert(s.idx.end(), geps.begin(), geps.end());
        return s;
    }
    return std::nullopt;
}

bool PartialEvaluate::run(ir::Module *module) {
    bool modified = false;
    module->for_each_func([&](std::shared_ptr<ir::Function> f) {
        // Loop-level partial evaluation (interpreter-driven, float-friendly, with local alloca memory replay):
        // - Innermost loop, single exit, known small trip count
        // - No CALL inside the loop
        // - Memory only via function-local alloca bases; preheader constant stores are replayed into stub entry
        // - All external operands must be constants, except allowed alloca bases which will be remapped
        // For each exit LCSSA phi (i32/f32), clone the loop region into a stub function and execute via interpreter.
        auto &forest = f->opt_info.loop_forest;
        for (auto it = forest.begin(); it != forest.end(); ++it) {
            auto loop = *it;
            if (!loop) continue;
            if (!loop->trip_count.has_value()) continue;
            int trip_count = *loop->trip_count;
            if (trip_count < 0 || trip_count > 4096) continue;                    // conservative limit
            if (!loop->children.empty()) continue;                                // innermost only
            if (loop->exits.size() != 1 || loop->exitings.size() != 1) continue;  // single-exit/single-exiting
            auto exit = *loop->exits.begin();
            auto exiting = *loop->exitings.begin();

            // Reject loops containing calls; collect memory bases (must be local allocas)
            bool has_unsupported = false;
            std::unordered_set<std::shared_ptr<ir::Value>> mem_bases;
            for (auto &bb : loop->blocks) {
                for (auto &ins : bb->get_instructions_ref()) {
                    using IT = ir::Instruction::InstructionType;
                    auto ty = ins->get_ins_type();
                    if (ty == IT::CALL) {
                        has_unsupported = true;
                        break;
                    }
                    if (ty == IT::LOAD || ty == IT::STORE) {
                        std::shared_ptr<ir::Value> addr = (ty == IT::LOAD)
                                                              ? std::dynamic_pointer_cast<ir::Load>(ins)->addr()
                                                              : std::dynamic_pointer_cast<ir::Store>(ins)->addr();
                        auto sig = decompose_addr(addr);
                        if (!sig) {
                            has_unsupported = true;
                            break;
                        }
                        auto base = sig->base;
                        auto base_alloca = std::dynamic_pointer_cast<ir::Alloca>(base);
                        if (!base_alloca) {
                            has_unsupported = true;
                            break;
                        }
                        if (!opt::util::is_local(base_alloca, f)) {
                            has_unsupported = true;
                            break;
                        }
                        mem_bases.insert(base_alloca);
                    }
                }
                if (has_unsupported) break;
            }
            if (has_unsupported) continue;

            // Ensure all external operands are constants, except allowed alloca bases
            auto loop_contains = [&](const std::shared_ptr<ir::Value> &v) { return loop->defined(v); };
            bool external_nonconst = false;
            for (auto &bb : loop->blocks) {
                for (auto &ins : bb->get_instructions_ref()) {
                    for (auto &opv : ins->get_operands_ref()) {
                        if (loop_contains(opv)) continue;
                        if (std::dynamic_pointer_cast<ir::Constant>(opv)) continue;
                        if (mem_bases.count(opv)) continue;
                        if (std::dynamic_pointer_cast<ir::Alloca>(opv) && opt::util::is_local(opv, f)) {
                            mem_bases.insert(opv);
                            continue;
                        }
                        external_nonconst = true;
                        break;
                    }
                    if (external_nonconst) break;
                }
                if (external_nonconst) break;
            }
            if (external_nonconst) continue;

            // Process each LCSSA phi at the single exit
            for (auto &phi : opt::util::get_phis(exit)) {
                if (!phi->is_lcssa) continue;
                if (phi->get_operands_ref().size() != 2) continue;
                auto phity = phi->get_type();
                if (!phity->is_integer_ty() && !phity->is_float_ty()) continue;

                // Identify the loop-provided incoming value for this phi from the exiting block
                auto loop_val = opt::util::get_phi_value(phi, exiting);
                if (!loop_val) continue;

                // Build a stub function that contains only the loop region; return the mapped loop_val when exiting
                auto fty = ir::FunctionType::get(phity, {});
                auto stub = std::make_shared<ir::Function>(fty, "@" + gen_block_name());
                module->add_function(stub);
                auto entry = std::make_shared<ir::BasicBlock>(stub, gen_block_name());
                stub->add_basic_block(stub->get_basic_blocks_ref().end(), entry);

                // Map original loop basic blocks to cloned blocks in stub
                std::unordered_map<std::shared_ptr<ir::Value>, std::shared_ptr<ir::Value>> val_map;
                std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::shared_ptr<ir::BasicBlock>> bb_map;
                for (auto &bb : loop->blocks) {
                    auto nbb = std::make_shared<ir::BasicBlock>(stub, gen_block_name());
                    stub->add_basic_block(stub->get_basic_blocks_ref().end(), nbb);
                    bb_map[bb] = nbb;
                    val_map[bb] = nbb;  // blocks are also Values
                }
                // Preheader maps to entry for PHI incoming adjustment
                if (loop->pre_header) {
                    val_map[loop->pre_header] = entry;
                }

                // Create cloned allocas in entry and map from original allocas
                for (const auto &base : mem_bases) {
                    auto orig_alloca = std::dynamic_pointer_cast<ir::Alloca>(base);
                    if (!orig_alloca) continue;
                    auto content_ty = orig_alloca->get_content_type();
                    auto new_alloca = ir::Alloca::create(entry, content_ty, gen_local_var_name());
                    val_map[orig_alloca] = new_alloca;
                }

                // Clone instructions block by block
                for (auto &bb : loop->blocks) {
                    auto nbb = bb_map[bb];
                    for (auto &ins : bb->get_instructions_ref()) {
                        auto clone = ins->clone();
                        nbb->add_instruction(nbb->get_instructions_ref().end(), clone);
                        val_map[ins] = clone;
                    }
                }

                // Remap operands for all cloned instructions
                for (auto &bb : loop->blocks) {
                    auto nbb = bb_map[bb];
                    for (auto &nins : nbb->get_instructions_ref()) {
                        opt::util::substitute_operand(nins, val_map);
                    }
                }

                // Adjust header PHIs: redirect preheader incoming to entry block
                auto header = loop->header;
                auto nheader = bb_map[header];
                for (auto &nphi : opt::util::get_phis(nheader)) {
                    // Remove any incoming from unknown blocks; keep backedge and replace preheader with entry
                    std::vector<std::shared_ptr<ir::BasicBlock>> to_remove;
                    for (auto &opv : nphi->get_operands_ref()) {
                        auto blk = opt::util::get_phi_block(nphi, opv);
                        if (!blk) continue;
                        if (bb_map.count(blk)) continue;  // keep
                        // This is from preheader in original; redirect to entry
                        to_remove.push_back(blk);
                    }
                    for (auto &rb : to_remove) {
                        opt::util::remove_phi_block(nphi, rb);
                    }
                    // If preheader existed, add entry incoming using the same value as original preheader incoming
                    if (loop->pre_header) {
                        auto orig_phi =
                            std::dynamic_pointer_cast<ir::Phi>(opt::util::get_phi_value(nphi, loop->pre_header));
                        // Not reliable to query; instead fetch original phi's preheader incoming via original
                        // Reconstruct: original counterpart of nphi is some phi in header; we can derive by reverse map
                        // Simpler: do nothing here; the operand remap already replaced preheader block with entry via
                        // val_map
                    }
                }

                // Replay constant inits from preheader for each tracked alloca address
                if (loop->pre_header) {
                    std::unordered_map<AddrSig, std::shared_ptr<ir::Constant>, AddrSigHash> init_map;
                    for (auto &inst : loop->pre_header->get_instructions_ref()) {
                        if (auto st = std::dynamic_pointer_cast<ir::Store>(inst)) {
                            auto cval = std::dynamic_pointer_cast<ir::Constant>(st->val());
                            if (!cval) continue;
                            auto sig = decompose_addr(st->addr());
                            if (!sig) continue;
                            if (!mem_bases.count(sig->base)) continue;
                            bool all_const_idx = true;
                            for (const auto &iv : sig->idx) {
                                if (!std::dynamic_pointer_cast<ir::ConstantInt>(iv)) {
                                    all_const_idx = false;
                                    break;
                                }
                            }
                            if (!all_const_idx) continue;
                            init_map[*sig] = cval;
                        }
                    }
                    for (const auto &kv : init_map) {
                        const auto &sig = kv.first;
                        auto cval = kv.second;
                        auto it_alloca = val_map.find(sig.base);
                        if (it_alloca == val_map.end()) continue;
                        auto cloned_alloca = it_alloca->second;
                        std::shared_ptr<ir::Value> addr = cloned_alloca;
                        if (!sig.idx.empty()) {
                            std::vector<std::shared_ptr<ir::Value>> idx_list = sig.idx;
                            addr = ir::Getelementptr::create(entry, cloned_alloca, idx_list, gen_local_var_name());
                        }
                        (void)ir::Store::create(entry, cval, addr, gen_local_var_name());
                    }
                }

                // Replace the branch to exit in the cloned exiting block with a return of the mapped loop value
                auto nexciting = bb_map[exiting];
                auto term = nexciting->tail_instruction();
                if (term) {
                    // Find the mapped loop value
                    auto mapped_loop_val_it = val_map.find(loop_val);
                    if (mapped_loop_val_it == val_map.end()) {
                        // Fallback: cleanup and skip if mapping missing
                        opt::util::remove_function(module, stub);
                        continue;
                    }
                    auto mapped_loop_val = mapped_loop_val_it->second;
                    opt::util::remove_instruction_from_parent_basic_block(term);
                    auto ret_created = ir::Ret::create(nexciting, mapped_loop_val, gen_block_name());
                    (void)ret_created;
                }

                // Connect entry to cloned header
                auto br_created = ir::Br::create(entry, bb_map[loop->header], gen_block_name());
                (void)br_created;

                // Execute the stub via interpreter
                opt::exec::Interpreter interp{100'000'000ULL, 1 << 20, 256, false};
                auto eres = interp.execute(*module, stub, {}, nullptr);
                if (std::holds_alternative<std::shared_ptr<ir::Constant>>(eres)) {
                    auto cres = std::get<std::shared_ptr<ir::Constant>>(eres);
                    opt::util::substitute(phi, cres);
                    modified = true;
                }
                // Remove the temporary stub function to avoid polluting the module
                opt::util::remove_function(module, stub);
            }
        }
    });
    return modified;
}

}  // namespace opt::pass
