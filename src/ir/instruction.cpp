#include "instruction.hpp"

#include <cassert>
#include <memory>
#include <string>
#include <unordered_map>

#include "type.hpp"
#include "value.hpp"
// implementation for `create` method
namespace ir {
std::shared_ptr<Ret> Ret::create(const std::shared_ptr<BasicBlock> &parent_block,
                                 std::shared_ptr<Value> &val,
                                 std::string name) {
    std::shared_ptr<Ret> ret(new Ret(parent_block, val, name));
    ret->add_operand(val);
    val->add_user(ret);
    return ret;
}

std::shared_ptr<Ret> Ret::create(const std::shared_ptr<BasicBlock> &parent_block, std::string name) {
    std::shared_ptr<Ret> ret(new Ret(parent_block, name));
    return ret;
}

std::shared_ptr<Br> Br::create(const std::shared_ptr<BasicBlock> &parent_block,
                               const std::shared_ptr<BasicBlock> &target,
                               std::string name) {
    std::shared_ptr<Br> br(new Br(parent_block, name));
    br->add_operand(target);
    target->add_user(br);
    return br;
}

std::shared_ptr<Br> Br::create(const std::shared_ptr<BasicBlock> &parent_block,
                               const std::shared_ptr<Value> &cond,
                               const std::shared_ptr<BasicBlock> &true_target,
                               const std::shared_ptr<BasicBlock> &false_target,
                               std::string name) {
    std::shared_ptr<Br> br(new Br(parent_block, name));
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
    std::shared_ptr<BinaryInstructionImpl<ty>> ins(new BinaryInstructionImpl<ty>(parent_block, left->get_type(), name));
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
    std::shared_ptr<ConversionInstrcutionImpl<ty>> ins(
        new ConversionInstrcutionImpl<ty>(parent_block, target_type, name));
    ins->add_operand(val);
    val->add_user(ins);
    return ins;
}

std::shared_ptr<FNeg> FNeg::create(const std::shared_ptr<BasicBlock> &parent_block,
                                   const std::shared_ptr<Value> &val,
                                   std::string name) {
    assert(val->get_type() == FloatType::get());
    std::shared_ptr<FNeg> fneg(new FNeg(parent_block, name));
    fneg->add_operand(val);
    val->add_user(fneg);
    return fneg;
}

std::shared_ptr<Alloca> Alloca::create(const std::shared_ptr<BasicBlock> &parent_block,
                                       const std::shared_ptr<Type> &content_type,
                                       std::string name) {
    std::shared_ptr<Alloca> alloca_(new Alloca(parent_block, content_type, name));  // NOLINT
    return alloca_;
}

}  // namespace ir

// implementation for `to_string` method
namespace ir {
std::string Ret::to_string() const {
    std::string res = "ret ";
    if (is_void) {
        res += "void";
    } else {
        res += type->to_string();
        res += " ";
        res += operands[0]->get_name();
    }
    return res;
}

std::string Br::to_string() const {
    if (!is_cond_branch()) return "br label " + operands[0]->get_name();
    std::string res = "br i1" + operands[0]->get_name();
    res += ", label ";
    res += operands[1]->get_name();
    res += ", label ";
    res += operands[2]->get_name();
    return res;
}

template <Instruction::InstructionType ty>
std::string BinaryInstructionImpl<ty>::to_string() const {
    extern std::unordered_map<InstructionType, std::string> INS_TYPE_TO_STRING_MAP;  // NOLINT
    return name + " = " + INS_TYPE_TO_STRING_MAP.at(ty) + " " + operands[0]->get_name() + ", " +
           operands[1]->get_name();
}

std::string FNeg::to_string() const { return name + " = fneg " + operands[0]->get_name(); }

std::string Alloca::to_string() const {
    return name + " = alloca " + std::dynamic_pointer_cast<PointerType>(type)->get_reference_type()->to_string();
}

}  // namespace ir

// implementation for other method
namespace ir {
constexpr bool Br::is_cond_branch() const { return operands.size() == 3; }
}  // namespace ir