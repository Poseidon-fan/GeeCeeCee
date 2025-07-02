#include <algorithm>
#include <memory>

#include "ir/mod.hpp"
#include "ir/value.hpp"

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
                auto &us = operand->get_users_ref();
                us.erase(
                    std::remove_if(
                        us.begin(), us.end(), [&user](const std::weak_ptr<ir::User> &w) { return w.lock() == user; }),
                    us.end());
            }
        }
        user->get_operands_ref().clear();
    }
}

void remove_instruction(const std::shared_ptr<ir::Instruction> &instruction) { remove_value(instruction); }

void remove_basic_block(const std::shared_ptr<ir::BasicBlock> &basic_block) {
    for (const auto &instruction : basic_block->get_instructions_ref()) {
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
    auto &basic_blocks = basic_block->get_parent_func().lock()->get_basic_blocks_ref();
    basic_blocks.erase(std::remove(basic_blocks.begin(), basic_blocks.end(), basic_block), basic_blocks.end());
}

void substitude_operand(std::shared_ptr<ir::User> user, size_t pos, std::shared_ptr<ir::Value> new_operand) {
    auto &old_operand = user->get_operands_ref()[pos];
    auto &users = old_operand->get_users_ref();

    // remove user in old operand's users
    users.erase(std::remove_if(
                    users.begin(), users.end(), [&user](const std::weak_ptr<ir::User> &w) { return w.lock() == user; }),
                users.end());
    // set new opernad
    user->get_operands_ref()[pos] = new_operand;
    // add user to new operand's users
    new_operand->add_user(user);
}

void substitude_operand(std::shared_ptr<ir::User> user,
                        std::shared_ptr<ir::Value> old_operand,
                        std::shared_ptr<ir::Value> new_operand) {
    for (size_t i = 0; i < user->get_operands_ref().size(); i++) {
        if (user->get_operands_ref()[i] == old_operand) {
            substitude_operand(user, i, new_operand);
        }
    }
}

inline void substitude(const std::shared_ptr<ir::Instruction> &cur, const std::shared_ptr<ir::Instruction> &target) {
    if (cur == target) return;

    // substitude from user
    for (const auto &weak_user : cur->get_users_ref()) {
        substitude_operand(weak_user.lock(), cur, target);
    }
    assert(cur->get_users_ref().empty());

    // remove from operand
    for (const auto &operand : cur->get_operands_ref()) {
        operand->remove_user(cur);
    }
}

}  // namespace opt::util
