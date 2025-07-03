#include <algorithm>
#include <memory>

#include "ir/mod.hpp"
#include "ir/value.hpp"
#include "log.hpp"

namespace opt::util {
void remove_value(const std::shared_ptr<ir::Value> &value) {
    // remove from all users' operands
    for (const auto &weak_user : value->get_users_ref()) {
        if (auto user = weak_user.lock()) {
            auto &ops = user->get_operands_ref();
            ops.erase(std::remove_if(
                          ops.begin(), ops.end(), [&value](const std::shared_ptr<ir::Value> &v) { return v == value; }),
                      ops.end());
        }
    }
    value->get_users_ref().clear();

    // if value is a user, remove from all operands' users
    if (auto user = std::dynamic_pointer_cast<ir::User>(value)) {
        for (auto &operand : user->get_operands_ref()) {
            if (operand) {
                operand->remove_user(user);
            }
        }
        user->get_operands_ref().clear();
    }
}

void remove_instruction(const std::shared_ptr<ir::Instruction> &instruction) {
    remove_value(instruction);
    instruction->get_parent_block().lock()->get_instructions_ref().erase(instruction->node);
}

void remove_basic_block(const std::shared_ptr<ir::BasicBlock> &basic_block) {
    // make a copy to avoid potential iterator invalidation
    auto instructions_copy = basic_block->get_instructions_ref();
    for (const auto &instruction : instructions_copy) {
        remove_value(instruction);
    }

    for (const auto &weak_successor : basic_block->get_successors_ref()) {
        if (auto successor = weak_successor.lock()) {
            successor->remove_predecessor(basic_block);
        }
    }
    for (const auto &weak_predecessor : basic_block->get_predecessors_ref()) {
        if (auto predecessor = weak_predecessor.lock()) {
            predecessor->remove_successor(basic_block);
        }
    }
    basic_block->get_parent_func().lock()->get_basic_blocks_ref().erase(basic_block->node);
}

void substitute_operand(std::shared_ptr<ir::User> user, size_t pos, std::shared_ptr<ir::Value> new_operand) {
    auto &old_operand = user->get_operands_ref()[pos];

    // remove user from old operand's users using the remove_user method
    old_operand->remove_user(user);

    // set new operand
    user->get_operands_ref()[pos] = new_operand;
    // add user to new operand's users
    new_operand->add_user(user);
}

void substitute_for_phi(std::shared_ptr<ir::Phi> phi,
                        std::shared_ptr<ir::BasicBlock> basic_block,
                        std::shared_ptr<ir::Value> new_value) {
    auto &operands = phi->get_operands_ref();
    auto it = std::find(operands.begin(), operands.end(), basic_block);
    if (it != operands.end()) {
        // [value, basic_block] pair is found
        auto index = std::distance(operands.begin(), it);
        substitute_operand(phi, index - 1, new_value);
    } else {
        __builtin_unreachable();
    }
}

void substitute_operand(std::shared_ptr<ir::User> user,
                        std::shared_ptr<ir::Value> old_operand,
                        std::shared_ptr<ir::Value> new_operand) {
    for (size_t i = 0; i < user->get_operands_ref().size(); i++) {
        if (user->get_operands_ref()[i] == old_operand) {
            substitute_operand(user, i, new_operand);
        }
    }
}

void replace_all_uses_with(std::shared_ptr<ir::Value> ori, std::shared_ptr<ir::Value> replacement) {
    // make a copy to avoid iterator invalidation
    auto users_copy = ori->get_users_ref();
    for (const auto &weak_user : users_copy) {
        if (auto user = weak_user.lock()) {
            substitute_operand(user, ori, replacement);
        }
    }
}

ir::InstructionNode substitute(const std::shared_ptr<ir::Instruction> &cur, const std::shared_ptr<ir::Value> &target) {
    if (cur == target) {
        logger::ERROR("[opt::util::substitute] cur == target");
        __builtin_unreachable();
    }

    replace_all_uses_with(cur, target);
    assert(cur->get_users_ref().empty());

    // remove from operand
    for (const auto &operand : cur->get_operands_ref()) {
        operand->remove_user(cur);
    }

    // remove from parent block
    return cur->get_parent_block().lock()->get_instructions_ref().erase(cur->node);
}

static int phi_cnt = 0;

std::string gen_phi_name() { return "%phi_" + std::to_string(phi_cnt++); }

}  // namespace opt::util
