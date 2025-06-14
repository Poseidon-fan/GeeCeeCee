#include "instruction.hpp"

#include <memory>
#include <string>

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

std::shared_ptr<Ret> Ret::create(const std::shared_ptr<BasicBlock> &parent_block, std::string name) {
    auto ret = std::make_shared<Ret>(parent_block, name);
    return ret;
}

std::shared_ptr<Br> Br::create(const std::shared_ptr<BasicBlock> &parent_block,
                               const std::shared_ptr<BasicBlock> &target,
                               std::string name) {
    auto br = std::make_shared<Br>(parent_block, name);
    br->add_operand(target);
    target->add_user(br);
    return br;
}

std::shared_ptr<Br> Br::create(const std::shared_ptr<BasicBlock> &parent_block,
                               const std::shared_ptr<Value> &cond,
                               const std::shared_ptr<BasicBlock> &true_target,
                               const std::shared_ptr<BasicBlock> &false_target,
                               std::string name) {
    auto br = std::make_shared<Br>(parent_block, name);
    br->add_operand(cond);
    br->add_operand(true_target);
    br->add_operand(false_target);
    cond->add_user(br);
    true_target->add_user(br);
    false_target->add_user(br);
    return br;
}

template <Instruction::InstructionType ty>
std::shared_ptr<BinaryInstructionImpl<ty>> BinaryInstructionImpl<ty>::create(
    const std::shared_ptr<BasicBlock> &parent_block,
    const std::shared_ptr<Value> &left,
    const std::shared_ptr<Value> &right,
    std::string name) {
    auto ins = std::make_shared<BinaryInstructionImpl<ty>>(parent_block, left->get_type(), name);
    ins->add_operand(left);
    ins->add_operand(right);
    left->add_user(ins);
    right->add_user(ins);
    return ins;
}

template <Instruction::InstructionType ty>
std::shared_ptr<ConversionInstrcutionImpl<ty>> ConversionInstrcutionImpl<ty>::create(
    const std::shared_ptr<BasicBlock> &parent_block,
    const std::shared_ptr<Value> &val,
    const std::shared_ptr<Type> &target_type,
    std::string name) {
    auto ins = std::make_shared<ConversionInstrcutionImpl<ty>>(parent_block, target_type, name);
    ins->add_operand(val);
    val->add_user(ins);
    return ins;
}
}  // namespace ir