#include <algorithm>
#include <memory>

#include "ir/mod.hpp"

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

}  // namespace opt::util
