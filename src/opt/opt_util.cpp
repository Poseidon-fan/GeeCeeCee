#include "ir/mod.hpp"

namespace opr::util {
void remove_value(const std::shared_ptr<ir::Value> &value) {
    // remove from all users' operands
    for (const auto &weak_user : value->get_users_ref()) {
        if (auto user = weak_user.lock()) {
            auto &ops = user->get_operands_ref();
            ops.erase(std::remove(ops.begin(), ops.end(), value), ops.end());
        }
    }
    value->get_users_ref().clear();

    // if value is a user, remove from all operands' users
    if (auto user = std::dynamic_pointer_cast<ir::User>(value)) {
        for (auto &operand : user->get_operands_ref()) {
            if (operand) {
                auto &us = operand->get_users_ref();
                us.erase(std::remove_if(us.begin(),
                                        us.end(),
                                        [&user](const std::weak_ptr<ir::User> &w) {
                                            auto s = w.lock();
                                            return s == user;
                                        }),
                         us.end());
            }
        }
        user->get_operands_ref().clear();
    }
}
}  // namespace opr::util
