#include "log.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
static bool modified = false;
std::unordered_set<std::shared_ptr<ir::Instruction>> visited;
void schedule_early(std::shared_ptr<ir::Instruction> inst, std::shared_ptr<ir::Function> func);
void schedule_late(std::shared_ptr<ir::Instruction> inst);
bool movable(std::shared_ptr<ir::Instruction> inst);
std::shared_ptr<ir::BasicBlock> find_youngest_direct_ancestor(std::shared_ptr<ir::BasicBlock> block1,
                                                              std::shared_ptr<ir::BasicBlock> block2);

bool GlobalCodeMotion::run(ir::Module *module) {
    logger::INFO("Running GlobalCodeMotion...");
    modified = false;
    module->for_each_func([](auto &&function) {
        auto post_order_blocks = util::post_order_traversal_dom(function);

        std::vector<std::shared_ptr<ir::Instruction>> instructions;
        for (auto it = post_order_blocks.rbegin(); it != post_order_blocks.rend(); ++it) {
            auto &block = *it;
            for (auto &inst : block->get_instructions_ref()) {
                instructions.push_back(inst);
            }
        }

        // schedule early
        for (auto &inst : instructions) {
            schedule_early(inst, function);
        }
        visited.clear();

        // schedule late
        for (auto it = instructions.rbegin(); it != instructions.rend(); ++it) {
            schedule_late(*it);
        }
        visited.clear();
    });
    return modified;
}

void schedule_early(std::shared_ptr<ir::Instruction> inst, std::shared_ptr<ir::Function> func) {
    if (visited.find(inst) != visited.end() || !movable(inst)) {
        return;
    }
    visited.insert(inst);

    // add before the end of the entry block
    auto entry = func->entry_block();
    util::remove_instruction_from_parent_basic_block(inst);
    util::add_instruction_before(inst, entry->get_instructions_ref().back());

    for (auto &operand : inst->get_operands_ref()) {
        if (auto inst_operand = std::dynamic_pointer_cast<ir::Instruction>(operand)) {
            schedule_early(inst_operand, func);
            if (inst->get_parent_block().lock()->opt_info.dominance_depth <
                inst_operand->get_parent_block().lock()->opt_info.dominance_depth) {
                auto operand_block = inst_operand->get_parent_block().lock();
                util::remove_instruction_from_parent_basic_block(inst);
                util::add_instruction_before(inst, operand_block->get_instructions_ref().back());
            }
        }
    }
}

void schedule_late(std::shared_ptr<ir::Instruction> inst) {
    if (visited.find(inst) != visited.end() || !movable(inst)) {
        return;
    }
    visited.insert(inst);

    // calculate youngest ancestor
    std::shared_ptr<ir::BasicBlock> ancestor = nullptr;
    for (auto &user : inst->get_users_ref()) {
        if (auto inst_user = std::dynamic_pointer_cast<ir::Instruction>(user.lock())) {
            schedule_late(inst_user);
            if (auto phi = std::dynamic_pointer_cast<ir::Phi>(inst_user)) {
                for (auto &operand : inst_user->get_operands_ref()) {
                    if (auto inst_operand = std::dynamic_pointer_cast<ir::Instruction>(operand)) {
                        if (inst_operand == inst) {
                            ancestor = find_youngest_direct_ancestor(ancestor, util::get_phi_block(phi, inst_operand));
                        }
                    }
                }
            } else {
                auto user_block = inst_user->get_parent_block().lock();
                ancestor = find_youngest_direct_ancestor(ancestor, user_block);
            }
        }
    }

    // search for final position
    std::shared_ptr<ir::BasicBlock> best_position;
    if (!inst->get_users_ref().empty()) {
        best_position = ancestor;
        while (ancestor != inst->get_parent_block().lock()) {
            ancestor = ancestor->opt_info.immediate_dominator.lock();
            if (ancestor->opt_info.get_loop_depth() < best_position->opt_info.get_loop_depth() ||
                (ancestor->opt_info.successors.size() == 1 &&
                 ancestor->opt_info.successors.front().lock() == best_position)) {
                best_position = ancestor;
            }
        }
        util::remove_instruction_from_parent_basic_block(inst);
        util::add_instruction_before(inst, best_position->get_instructions_ref().back());
    }

    best_position = inst->get_parent_block().lock();
    for (auto &other_inst : best_position->get_instructions_ref()) {
        if (other_inst != inst && other_inst->get_ins_type() != ir::Instruction::InstructionType::PHI &&
            contains(other_inst->get_operands_ref(), inst)) {
            util::remove_instruction_from_parent_basic_block(inst);
            util::add_instruction_before(inst, other_inst);
            break;
        }
    }
}

std::shared_ptr<ir::BasicBlock> find_youngest_direct_ancestor(std::shared_ptr<ir::BasicBlock> block1,
                                                              std::shared_ptr<ir::BasicBlock> block2) {
    if (!block1) return block2;
    if (!block2) return block1;
    while (block1->opt_info.dominance_depth < block2->opt_info.dominance_depth) {
        block2 = block2->opt_info.immediate_dominator.lock();
    }
    while (block2->opt_info.dominance_depth < block1->opt_info.dominance_depth) {
        block1 = block1->opt_info.immediate_dominator.lock();
    }
    while (block1 != block2) {
        block1 = block1->opt_info.immediate_dominator.lock();
        block2 = block2->opt_info.immediate_dominator.lock();
    }
    return block1;
}

bool movable(std::shared_ptr<ir::Instruction> inst) {
    switch (inst->get_ins_type()) {
        case ir::Instruction::InstructionType::PHI:
        case ir::Instruction::InstructionType::BR:
        case ir::Instruction::InstructionType::RET:
        case ir::Instruction::InstructionType::STORE:
        case ir::Instruction::InstructionType::LOAD:
        case ir::Instruction::InstructionType::MEMSET:
        case ir::Instruction::InstructionType::ATOMICADD:
            return false;
        case ir::Instruction::InstructionType::CALL: {
            auto func = std::dynamic_pointer_cast<ir::Call>(inst)->get_function();
            // Java: if (callee.getName().equals("NELParallelFor") || callee.getName().equals("NELCacheLookup"))
            if (func->get_name() == "GCCParallelFor" || func->get_name() == "GCCCacheLookup") {
                return false;  // 这些函数调用不能移动
            }
            auto func_info = func->opt_info;
            return !ir::Function::is_lib(func) && func_info.is_pure && !func_info.has_inout;
        }
        default:
            return true;
    }
}

}  // namespace opt::pass
