#include "value.hpp"

#include <algorithm>
namespace ir {
int Value::generate_id() {
    static int cnt = 0;
    return cnt++;
}

void Value::add_user(std::shared_ptr<User> user) {
    // duplicate removal
    if (std::find_if(users.rbegin(), users.rend(), [&user](const std::weak_ptr<User> &u) {
            return u.lock() == user;
        }) == users.rend()) {
        users.push_back(user);
    }
}

void User::add_operand(std::shared_ptr<Value> operand) { operands.push_back(operand); }

}  // namespace ir