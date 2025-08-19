// Function Memoization Pass
// Adds memoization cache to recursive pure functions to avoid redundant computation
// Complete implementation with parameter matching and cache storage

#include <memory>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/support.hpp"
#include "ir/type.hpp"
#include "ir/value.hpp"
#include "log.hpp"
#include "opt/pass.hpp"

namespace opt::pass {

struct MemoizationCandidate {
    std::shared_ptr<ir::Function> func;
    std::vector<std::shared_ptr<ir::Argument>> args;
    std::shared_ptr<ir::Type> return_type;
    int recursive_call_count;
};

static bool modified = false;
static std::vector<MemoizationCandidate> candidates_to_memoize;

// Configuration
static constexpr int MIN_RECURSIVE_CALLS = 2;
static constexpr int CACHE_SIZE = 1021;  // Prime number for better hash distribution
static constexpr int HASH_FACTOR = 7;    // Hash factor

// Check if function is suitable for memoization
static bool analyze_function_for_memoization(std::shared_ptr<ir::Function> func, MemoizationCandidate &result) {
    if (ir::Function::is_lib(func)) return false;
    if (func->is_main()) return false;
    if (func->get_basic_blocks_ref().empty()) return false;

    // Check return type (must be i32 or float)
    auto ret_type = func->get_return_type();
    if (!ret_type->is_integer_ty() && !ret_type->is_float_ty()) {
        return false;
    }

    // Check parameters (must be i32 or float, reasonable count)
    auto &args = func->get_arguments_ref();
    if (args.empty() || args.size() > 4) return false;

    for (auto &arg : args) {
        auto arg_type = arg->get_type();
        if (!arg_type->is_integer_ty() && !arg_type->is_float_ty()) {
            return false;
        }
    }

    // Count recursive calls and check for purity
    int recursive_calls = 0;
    bool has_side_effects = false;

    for (auto &block : func->get_basic_blocks_ref()) {
        for (auto &inst : block->get_instructions_ref()) {
            if (auto call = std::dynamic_pointer_cast<ir::Call>(inst)) {
                auto callee = call->get_function();
                if (callee == func) {
                    recursive_calls++;
                } else if (!ir::Function::is_lib(callee)) {
                    if (callee->opt_info.has_side_effect) {
                        has_side_effects = true;
                        break;
                    }
                }
            }
            // Check for memory writes (impure)
            if (inst->get_ins_type() == ir::Instruction::InstructionType::STORE) {
                auto store = std::dynamic_pointer_cast<ir::Store>(inst);
                auto addr = store->addr();
                if (!std::dynamic_pointer_cast<ir::Alloca>(addr)) {
                    has_side_effects = true;
                    break;
                }
            }
        }
        if (has_side_effects) break;
    }

    if (recursive_calls < MIN_RECURSIVE_CALLS || has_side_effects) {
        return false;
    }

    // Fill result
    result.func = func;
    result.args = args;
    result.return_type = ret_type;
    result.recursive_call_count = recursive_calls;

    logger::INFO("Memoization candidate: ",
                 func->get_name(),
                 " with ",
                 args.size(),
                 " args, ",
                 recursive_calls,
                 " recursive calls");

    return true;
}

// Complete memoization implementation following StatelessCache.cpp pattern
static void add_memoization_to_function(const MemoizationCandidate &candidate, ir::Module *module) {
    auto func = candidate.func;
    const auto &args = candidate.args;

    // Create cache table: [arg0, arg1, ..., result, has_value] per entry
    int entry_size = static_cast<int>(args.size()) + 1 + 1;  // args + result + has_value
    int total_size = CACHE_SIZE * entry_size;

    auto cache_array_type = ir::ArrayType::get(ir::IntegerType::get(32), total_size);
    auto cache_var = std::make_shared<ir::GlobalVariable>(ir::PointerType::get(cache_array_type),
                                                          std::make_shared<ir::ZeroInitializer>(cache_array_type),
                                                          false,
                                                          "@memo_cache_" + func->get_name().substr(1));

    // Add cache to module
    module->get_global_variables_ref().push_back(cache_var);

    // Split entry block after allocas (following StatelessCache pattern)
    auto entry_block = func->entry_block();
    auto split_point = entry_block->get_instructions_ref().begin();
    while (split_point != entry_block->get_instructions_ref().end() &&
           std::dynamic_pointer_cast<ir::Alloca>(*split_point)) {
        ++split_point;
    }

    // Create all blocks first
    auto cache_lookup_block = std::make_shared<ir::BasicBlock>(func, "cache_lookup");
    auto hash_fix_block = std::make_shared<ir::BasicBlock>(func, "hash_fix");
    auto hash_continue_block = std::make_shared<ir::BasicBlock>(func, "hash_continue");
    auto check_args_block = std::make_shared<ir::BasicBlock>(func, "check_args");
    auto cache_hit_block = std::make_shared<ir::BasicBlock>(func, "cache_hit");
    auto compute_block = std::make_shared<ir::BasicBlock>(func, "compute");

    // Insert blocks in execution order to avoid forward references
    auto insert_pos = std::next(entry_block->node);
    func->add_basic_block(insert_pos, cache_lookup_block);
    insert_pos = std::next(cache_lookup_block->node);
    func->add_basic_block(insert_pos, hash_fix_block);
    insert_pos = std::next(hash_fix_block->node);
    func->add_basic_block(insert_pos, hash_continue_block);
    insert_pos = std::next(hash_continue_block->node);
    func->add_basic_block(insert_pos, check_args_block);
    insert_pos = std::next(check_args_block->node);
    func->add_basic_block(insert_pos, cache_hit_block);
    insert_pos = std::next(cache_hit_block->node);
    func->add_basic_block(insert_pos, compute_block);

    // Move original logic to compute block (preserve control flow)
    std::list<std::shared_ptr<ir::Instruction>> to_move;
    for (auto it = split_point; it != entry_block->get_instructions_ref().end(); ++it) {
        to_move.push_back(*it);
    }

    for (auto &inst : to_move) {
        entry_block->erase_instruction(inst->node);
        inst->set_parent_block(compute_block);
        compute_block->add_instruction(compute_block->get_instructions_ref().end(), inst);
    }

    // CRITICAL FIX: Update all branches that target the original entry block
    // to now target the compute block instead
    for (auto &func_block : func->get_basic_blocks_ref()) {
        auto tail = func_block->tail_instruction();
        if (auto br = std::dynamic_pointer_cast<ir::Br>(tail)) {
            // Check all operands for branches to the original entry block
            auto &operands = br->get_operands_ref();
            for (auto &operand : operands) {
                if (operand == entry_block) {
                    // Replace with compute block
                    operand->remove_user(br);
                    operand = compute_block;
                    compute_block->add_user(br);
                }
            }
        }
    }

    // Jump from entry to cache lookup
    auto entry_jump = ir::Br::create(entry_block, cache_lookup_block, gen_local_var_name());
    entry_block->add_instruction(entry_block->get_instructions_ref().end(), entry_jump);

    // === Cache Lookup Block ===
    auto zero_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
    auto one_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 1);
    auto factor_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), HASH_FACTOR);
    auto cache_size_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), CACHE_SIZE);
    auto entry_size_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), entry_size);

    // Compute hash: hash = (arg0 + arg1 * 7 + arg2 * 49 + ...) % CACHE_SIZE
    std::shared_ptr<ir::Value> hash_val = args[0];  // Start with first argument
    std::shared_ptr<ir::Value> current_factor = factor_const;

    for (size_t i = 1; i < args.size(); ++i) {
        auto arg_contrib = ir::Mul::create(cache_lookup_block, args[i], current_factor, gen_local_var_name());
        cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), arg_contrib);

        auto new_hash = ir::Add::create(cache_lookup_block, hash_val, arg_contrib, gen_local_var_name());
        cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), new_hash);
        hash_val = new_hash;

        if (i + 1 < args.size()) {
            auto new_factor = ir::Mul::create(cache_lookup_block, current_factor, factor_const, gen_local_var_name());
            cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), new_factor);
            current_factor = new_factor;
        }
    }

    // hash_index = (hash % CACHE_SIZE) * entry_size
    auto hash_mod = ir::SRem::create(cache_lookup_block, hash_val, cache_size_const, gen_local_var_name());
    cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), hash_mod);

    // Make hash positive
    auto hash_neg =
        ir::ICmp::create(cache_lookup_block, ir::ICmp::ICmpType::SLT, hash_mod, zero_const, gen_local_var_name());
    cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), hash_neg);

    auto hash_corrected = ir::Add::create(cache_lookup_block, hash_mod, cache_size_const, gen_local_var_name());
    cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), hash_corrected);

    // hash_fix_block and hash_continue_block already created above

    auto hash_branch =
        ir::Br::create(cache_lookup_block, hash_neg, hash_fix_block, hash_continue_block, gen_local_var_name());
    cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), hash_branch);

    // Hash fix block
    auto fix_jump = ir::Br::create(hash_fix_block, hash_continue_block, gen_local_var_name());
    hash_fix_block->add_instruction(hash_fix_block->get_instructions_ref().end(), fix_jump);

    // Hash continue block with phi
    auto positive_hash = ir::Phi::create(hash_continue_block,
                                         {hash_mod, hash_corrected},
                                         {cache_lookup_block, hash_fix_block},
                                         ir::IntegerType::get(32),
                                         gen_local_var_name());
    hash_continue_block->add_instruction(hash_continue_block->get_instructions_ref().end(), positive_hash);

    auto cache_index = ir::Mul::create(hash_continue_block, positive_hash, entry_size_const, gen_local_var_name());
    hash_continue_block->add_instruction(hash_continue_block->get_instructions_ref().end(), cache_index);

    // Get cache entry pointer
    auto cache_entry =
        ir::Getelementptr::create(hash_continue_block, cache_var, {zero_const, cache_index}, gen_local_var_name());
    hash_continue_block->add_instruction(hash_continue_block->get_instructions_ref().end(), cache_entry);

    // Check has_value flag
    auto has_value_offset = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), entry_size - 1);
    auto has_value_ptr =
        ir::Getelementptr::create(hash_continue_block, cache_entry, {has_value_offset}, gen_local_var_name());
    hash_continue_block->add_instruction(hash_continue_block->get_instructions_ref().end(), has_value_ptr);

    auto has_value = ir::Load::create(hash_continue_block, has_value_ptr, gen_local_var_name());
    hash_continue_block->add_instruction(hash_continue_block->get_instructions_ref().end(), has_value);

    auto is_cached =
        ir::ICmp::create(hash_continue_block, ir::ICmp::ICmpType::NE, has_value, zero_const, gen_local_var_name());
    hash_continue_block->add_instruction(hash_continue_block->get_instructions_ref().end(), is_cached);

    // check_args_block already created above

    // Branch: if has_value, check args; otherwise compute
    auto lookup_branch =
        ir::Br::create(hash_continue_block, is_cached, check_args_block, compute_block, gen_local_var_name());
    hash_continue_block->add_instruction(hash_continue_block->get_instructions_ref().end(), lookup_branch);

    // === Check Arguments Block ===
    // Verify that ALL stored arguments match current call arguments
    std::shared_ptr<ir::Value> all_match = one_const;

    for (size_t i = 0; i < args.size(); ++i) {
        auto arg_offset = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(i));
        auto stored_arg_ptr =
            ir::Getelementptr::create(check_args_block, cache_entry, {arg_offset}, gen_local_var_name());
        check_args_block->add_instruction(check_args_block->get_instructions_ref().end(), stored_arg_ptr);

        auto stored_arg = ir::Load::create(check_args_block, stored_arg_ptr, gen_local_var_name());
        check_args_block->add_instruction(check_args_block->get_instructions_ref().end(), stored_arg);

        auto arg_match =
            ir::ICmp::create(check_args_block, ir::ICmp::ICmpType::EQ, stored_arg, args[i], gen_local_var_name());
        check_args_block->add_instruction(check_args_block->get_instructions_ref().end(), arg_match);

        if (i == 0) {
            all_match = arg_match;
        } else {
            auto new_match = ir::And::create(check_args_block, all_match, arg_match, gen_local_var_name());
            check_args_block->add_instruction(check_args_block->get_instructions_ref().end(), new_match);
            all_match = new_match;
        }
    }

    auto args_branch =
        ir::Br::create(check_args_block, all_match, cache_hit_block, compute_block, gen_local_var_name());
    check_args_block->add_instruction(check_args_block->get_instructions_ref().end(), args_branch);

    // === Cache Hit Block ===
    // Load cached result
    auto result_offset = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(args.size()));
    auto result_ptr = ir::Getelementptr::create(cache_hit_block, cache_entry, {result_offset}, gen_local_var_name());
    cache_hit_block->add_instruction(cache_hit_block->get_instructions_ref().end(), result_ptr);

    auto cached_result = ir::Load::create(cache_hit_block, result_ptr, gen_local_var_name());
    cache_hit_block->add_instruction(cache_hit_block->get_instructions_ref().end(), cached_result);

    // Convert result type if needed
    std::shared_ptr<ir::Value> final_result = cached_result;
    if (candidate.return_type->is_float_ty()) {
        auto bitcast = ir::Bitcast::create(cache_hit_block, cached_result, candidate.return_type, gen_local_var_name());
        cache_hit_block->add_instruction(cache_hit_block->get_instructions_ref().end(), bitcast);
        final_result = bitcast;
    }

    auto hit_ret = ir::Ret::create(cache_hit_block, final_result, gen_local_var_name());
    cache_hit_block->add_instruction(cache_hit_block->get_instructions_ref().end(), hit_ret);

    // === Add Cache Storage to All Return Instructions ===
    // Following StatelessCache.cpp pattern: modify all return sites
    std::vector<std::shared_ptr<ir::BasicBlock>> blocks_to_process;
    for (auto &block : func->get_basic_blocks_ref()) {
        blocks_to_process.push_back(block);
    }

    for (auto &block : blocks_to_process) {
        // Skip our newly created blocks
        if (block == entry_block || block == cache_lookup_block || block == hash_fix_block ||
            block == hash_continue_block || block == check_args_block || block == cache_hit_block)
            continue;

        auto tail = block->tail_instruction();
        if (auto ret = std::dynamic_pointer_cast<ir::Ret>(tail)) {
            if (!ret->get_operands_ref().empty()) {
                auto ret_val = ret->get_operands_ref()[0];

                // Recompute cache location in this block
                // Hash calculation (same as in lookup block)
                std::shared_ptr<ir::Value> local_hash = args[0];
                std::shared_ptr<ir::Value> local_factor = factor_const;

                for (size_t i = 1; i < args.size(); ++i) {
                    auto contrib = ir::Mul::create(block, args[i], local_factor, gen_local_var_name());
                    block->add_instruction(ret->node, contrib);

                    auto new_hash = ir::Add::create(block, local_hash, contrib, gen_local_var_name());
                    block->add_instruction(ret->node, new_hash);
                    local_hash = new_hash;

                    if (i + 1 < args.size()) {
                        auto new_factor = ir::Mul::create(block, local_factor, factor_const, gen_local_var_name());
                        block->add_instruction(ret->node, new_factor);
                        local_factor = new_factor;
                    }
                }

                auto local_hash_mod = ir::SRem::create(block, local_hash, cache_size_const, gen_local_var_name());
                block->add_instruction(ret->node, local_hash_mod);

                // Make positive (simplified using conditional add)
                auto local_hash_neg =
                    ir::ICmp::create(block, ir::ICmp::ICmpType::SLT, local_hash_mod, zero_const, gen_local_var_name());
                block->add_instruction(ret->node, local_hash_neg);

                auto neg_mask = ir::ZExt::create(block, local_hash_neg, ir::IntegerType::get(32), gen_local_var_name());
                block->add_instruction(ret->node, neg_mask);

                auto correction = ir::Mul::create(block, neg_mask, cache_size_const, gen_local_var_name());
                block->add_instruction(ret->node, correction);

                auto final_hash = ir::Add::create(block, local_hash_mod, correction, gen_local_var_name());
                block->add_instruction(ret->node, final_hash);

                auto local_cache_index = ir::Mul::create(block, final_hash, entry_size_const, gen_local_var_name());
                block->add_instruction(ret->node, local_cache_index);

                auto local_cache_entry =
                    ir::Getelementptr::create(block, cache_var, {zero_const, local_cache_index}, gen_local_var_name());
                block->add_instruction(ret->node, local_cache_entry);

                // Store arguments to cache
                for (size_t i = 0; i < args.size(); ++i) {
                    auto local_arg_offset =
                        std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(i));
                    auto local_arg_ptr =
                        ir::Getelementptr::create(block, local_cache_entry, {local_arg_offset}, gen_local_var_name());
                    block->add_instruction(ret->node, local_arg_ptr);

                    auto store_arg = ir::Store::create(block, args[i], local_arg_ptr, gen_local_var_name());
                    block->add_instruction(ret->node, store_arg);
                }

                // Store result
                auto local_result_offset =
                    std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(args.size()));
                auto local_result_ptr =
                    ir::Getelementptr::create(block, local_cache_entry, {local_result_offset}, gen_local_var_name());
                block->add_instruction(ret->node, local_result_ptr);

                // Convert result to i32 if needed for storage
                std::shared_ptr<ir::Value> store_val = ret_val;
                if (ret_val->get_type()->is_float_ty()) {
                    auto bitcast = ir::Bitcast::create(block, ret_val, ir::IntegerType::get(32), gen_local_var_name());
                    block->add_instruction(ret->node, bitcast);
                    store_val = bitcast;
                }

                auto store_result = ir::Store::create(block, store_val, local_result_ptr, gen_local_var_name());
                block->add_instruction(ret->node, store_result);

                // Mark as valid
                auto local_valid_offset = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), entry_size - 1);
                auto local_valid_ptr =
                    ir::Getelementptr::create(block, local_cache_entry, {local_valid_offset}, gen_local_var_name());
                block->add_instruction(ret->node, local_valid_ptr);

                auto store_valid = ir::Store::create(block, one_const, local_valid_ptr, gen_local_var_name());
                block->add_instruction(ret->node, store_valid);
            }
        }
    }

    logger::INFO("Added complete memoization for function: ",
                 func->get_name(),
                 " with cache size ",
                 total_size,
                 " (",
                 CACHE_SIZE,
                 " entries of ",
                 entry_size,
                 " elements each)");

    modified = true;
}

bool FunctionMemoization::run(ir::Module *module) {
    logger::INFO("Running FunctionMemoization...");
    modified = false;
    candidates_to_memoize.clear();

    // Find memoization candidates
    for (auto &func : module->get_functions_ref()) {
        MemoizationCandidate candidate;
        if (analyze_function_for_memoization(func, candidate)) {
            candidates_to_memoize.push_back(candidate);
        }
    }

    // Apply memoization to candidates
    for (const auto &candidate : candidates_to_memoize) {
        add_memoization_to_function(candidate, module);
    }

    logger::INFO("Memoized ", candidates_to_memoize.size(), " functions");

    return modified;
}

}  // namespace opt::pass
