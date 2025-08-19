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

// Configuration - optimized for performance
static constexpr int MIN_RECURSIVE_CALLS = 2;
static constexpr int CACHE_SIZE = 16384;  // 2^14 for efficient bitwise AND indexing
// Simple hash constants optimized for shift+add decomposition
static constexpr uint32_t HASH_MULT_1 = 33;    // arg0 * 33 = (arg0 << 5) + arg0
static constexpr uint32_t HASH_MULT_2 = 65;    // arg1 * 65 = (arg1 << 6) + arg1
static constexpr uint32_t HASH_MULT_3 = 129;   // arg2 * 129 = (arg2 << 7) + arg2
static constexpr uint32_t HASH_MULT_4 = 257;   // arg3 * 257 = (arg3 << 8) + arg3
static constexpr uint32_t HASH_OFFSET_1 = 17;  // Small prime offsets
static constexpr uint32_t HASH_OFFSET_2 = 37;
static constexpr uint32_t HASH_OFFSET_3 = 73;

// Generate optimized multiplication using shift+add for specific constants
static std::shared_ptr<ir::Value> generate_optimized_multiply(std::shared_ptr<ir::BasicBlock> block,
                                                              std::shared_ptr<ir::Value> value,
                                                              uint32_t multiplier,
                                                              ir::InstructionNode insert_pos) {
    switch (multiplier) {
        case 33: {  // value * 33 = (value << 5) + value
            auto shift5 = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 5);
            auto shifted = ir::Shl::create(block, value, shift5, gen_local_var_name());
            block->add_instruction(insert_pos, shifted);
            auto result = ir::Add::create(block, shifted, value, gen_local_var_name());
            block->add_instruction(insert_pos, result);
            return result;
        }
        case 65: {  // value * 65 = (value << 6) + value
            auto shift6 = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 6);
            auto shifted = ir::Shl::create(block, value, shift6, gen_local_var_name());
            block->add_instruction(insert_pos, shifted);
            auto result = ir::Add::create(block, shifted, value, gen_local_var_name());
            block->add_instruction(insert_pos, result);
            return result;
        }
        case 129: {  // value * 129 = (value << 7) + value
            auto shift7 = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 7);
            auto shifted = ir::Shl::create(block, value, shift7, gen_local_var_name());
            block->add_instruction(insert_pos, shifted);
            auto result = ir::Add::create(block, shifted, value, gen_local_var_name());
            block->add_instruction(insert_pos, result);
            return result;
        }
        case 257: {  // value * 257 = (value << 8) + value
            auto shift8 = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 8);
            auto shifted = ir::Shl::create(block, value, shift8, gen_local_var_name());
            block->add_instruction(insert_pos, shifted);
            auto result = ir::Add::create(block, shifted, value, gen_local_var_name());
            block->add_instruction(insert_pos, result);
            return result;
        }
        default: {  // Fallback to regular multiplication
            auto mult_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(multiplier));
            auto result = ir::Mul::create(block, value, mult_const, gen_local_var_name());
            block->add_instruction(insert_pos, result);
            return result;
        }
    }
}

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

    // Create blocks (simplified - no hash fix needed with power-of-2 cache)
    auto cache_lookup_block = std::make_shared<ir::BasicBlock>(func, "cache_lookup");
    auto hash_continue_block = std::make_shared<ir::BasicBlock>(func, "hash_continue");
    auto check_args_block = std::make_shared<ir::BasicBlock>(func, "check_args");
    auto cache_hit_block = std::make_shared<ir::BasicBlock>(func, "cache_hit");
    auto compute_block = std::make_shared<ir::BasicBlock>(func, "compute");

    // Insert blocks in execution order
    auto insert_pos = std::next(entry_block->node);
    func->add_basic_block(insert_pos, cache_lookup_block);
    insert_pos = std::next(cache_lookup_block->node);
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
    auto cache_mask_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), CACHE_SIZE - 1);
    auto entry_size_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), entry_size);

    // High-performance multiplicative hash for better distribution
    // hash = (arg0 * C1) ^ ((arg1 + OFFSET1) * C2) ^ ((arg2 + OFFSET2) * C3) ^ ...
    std::shared_ptr<ir::Value> hash_val = zero_const;

    if (args.size() >= 1) {
        auto arg0_hash = generate_optimized_multiply(
            cache_lookup_block, args[0], HASH_MULT_1, cache_lookup_block->get_instructions_ref().end());
        hash_val = arg0_hash;
    }

    if (args.size() >= 2) {
        auto offset1_const =
            std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(HASH_OFFSET_1));
        auto arg1_offset = ir::Add::create(cache_lookup_block, args[1], offset1_const, gen_local_var_name());
        cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), arg1_offset);
        auto arg1_hash = generate_optimized_multiply(
            cache_lookup_block, arg1_offset, HASH_MULT_2, cache_lookup_block->get_instructions_ref().end());
        auto new_hash = ir::Xor::create(cache_lookup_block, hash_val, arg1_hash, gen_local_var_name());
        cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), new_hash);
        hash_val = new_hash;
    }

    if (args.size() >= 3) {
        auto offset2_const =
            std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(HASH_OFFSET_2));
        auto arg2_offset = ir::Add::create(cache_lookup_block, args[2], offset2_const, gen_local_var_name());
        cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), arg2_offset);
        auto arg2_hash = generate_optimized_multiply(
            cache_lookup_block, arg2_offset, HASH_MULT_3, cache_lookup_block->get_instructions_ref().end());
        auto new_hash = ir::Xor::create(cache_lookup_block, hash_val, arg2_hash, gen_local_var_name());
        cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), new_hash);
        hash_val = new_hash;
    }

    if (args.size() >= 4) {
        auto offset3_const =
            std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(HASH_OFFSET_3));
        auto arg3_offset = ir::Add::create(cache_lookup_block, args[3], offset3_const, gen_local_var_name());
        cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), arg3_offset);
        auto arg3_hash = generate_optimized_multiply(
            cache_lookup_block, arg3_offset, HASH_MULT_4, cache_lookup_block->get_instructions_ref().end());
        auto final_hash = ir::Xor::create(cache_lookup_block, hash_val, arg3_hash, gen_local_var_name());
        cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), final_hash);
        hash_val = final_hash;
    }

    // Efficient indexing: slot = hash & (CACHE_SIZE - 1)  [NO srem needed!]
    auto cache_slot = ir::And::create(cache_lookup_block, hash_val, cache_mask_const, gen_local_var_name());
    cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), cache_slot);

    // Since we use power-of-2 cache size, no need for hash fix blocks
    // Jump directly to cache lookup logic
    auto direct_jump = ir::Br::create(cache_lookup_block, hash_continue_block, gen_local_var_name());
    cache_lookup_block->add_instruction(cache_lookup_block->get_instructions_ref().end(), direct_jump);

    // Hash continue block: compute cache index
    auto cache_index = ir::Mul::create(hash_continue_block, cache_slot, entry_size_const, gen_local_var_name());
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
        if (block == entry_block || block == cache_lookup_block || block == hash_continue_block ||
            block == check_args_block || block == cache_hit_block)
            continue;

        auto tail = block->tail_instruction();
        if (auto ret = std::dynamic_pointer_cast<ir::Ret>(tail)) {
            if (!ret->get_operands_ref().empty()) {
                auto ret_val = ret->get_operands_ref()[0];

                // Recompute cache location with optimized hash (same as lookup)
                std::shared_ptr<ir::Value> local_hash = zero_const;

                if (args.size() >= 1) {
                    auto arg0_hash = generate_optimized_multiply(block, args[0], HASH_MULT_1, ret->node);
                    local_hash = arg0_hash;
                }

                if (args.size() >= 2) {
                    auto offset1_const =
                        std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(HASH_OFFSET_1));
                    auto arg1_offset = ir::Add::create(block, args[1], offset1_const, gen_local_var_name());
                    block->add_instruction(ret->node, arg1_offset);
                    auto arg1_hash = generate_optimized_multiply(block, arg1_offset, HASH_MULT_2, ret->node);
                    auto new_local_hash = ir::Xor::create(block, local_hash, arg1_hash, gen_local_var_name());
                    block->add_instruction(ret->node, new_local_hash);
                    local_hash = new_local_hash;
                }

                if (args.size() >= 3) {
                    auto offset2_const =
                        std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(HASH_OFFSET_2));
                    auto arg2_offset = ir::Add::create(block, args[2], offset2_const, gen_local_var_name());
                    block->add_instruction(ret->node, arg2_offset);
                    auto arg2_hash = generate_optimized_multiply(block, arg2_offset, HASH_MULT_3, ret->node);
                    auto new_local_hash2 = ir::Xor::create(block, local_hash, arg2_hash, gen_local_var_name());
                    block->add_instruction(ret->node, new_local_hash2);
                    local_hash = new_local_hash2;
                }

                if (args.size() >= 4) {
                    auto offset3_const =
                        std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), static_cast<int>(HASH_OFFSET_3));
                    auto arg3_offset = ir::Add::create(block, args[3], offset3_const, gen_local_var_name());
                    block->add_instruction(ret->node, arg3_offset);
                    auto arg3_hash = generate_optimized_multiply(block, arg3_offset, HASH_MULT_4, ret->node);
                    auto new_local_hash3 = ir::Xor::create(block, local_hash, arg3_hash, gen_local_var_name());
                    block->add_instruction(ret->node, new_local_hash3);
                    local_hash = new_local_hash3;
                }

                // Efficient slot calculation: slot = hash & (CACHE_SIZE - 1)
                auto local_cache_slot = ir::And::create(block, local_hash, cache_mask_const, gen_local_var_name());
                block->add_instruction(ret->node, local_cache_slot);

                auto local_cache_index =
                    ir::Mul::create(block, local_cache_slot, entry_size_const, gen_local_var_name());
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

    logger::INFO("Added optimized memoization for function: ",
                 func->get_name(),
                 " with cache size ",
                 total_size,
                 " (",
                 CACHE_SIZE,
                 " entries of ",
                 entry_size,
                 " elements each, using bitwise AND indexing)");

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
