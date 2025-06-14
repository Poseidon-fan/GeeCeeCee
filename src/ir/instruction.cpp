#include "instruction.hpp"

#include <memory>

#include "value.hpp"
namespace ir {
std::shared_ptr<Ret> Ret::create(const std::shared_ptr<BasicBlock> &parent_block,
                                 std::shared_ptr<Value> &val,
                                 std::string name) {
    auto ret = std::make_shared<Ret>(parent_block, val, name);
    ret->add_operand(val);
    val->add_user(ret);
    return ret;
}
}  // namespace ir