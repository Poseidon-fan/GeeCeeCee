#include "instruction.hpp"

#include <cassert>
#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>

#include "type.hpp"
#include "value.hpp"
// implementation for `create` method
namespace ir {
std::shared_ptr<Ret> Ret::create(const std::shared_ptr<BasicBlock> &parent_block,
                                 const std::shared_ptr<Value> &val,
                                 std::string name) {
    std::shared_ptr<Ret> ret(new Ret(parent_block, val->get_type(), name));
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

std::shared_ptr<Load> Load::create(const std::shared_ptr<BasicBlock> &parent_block,
                                   const std::shared_ptr<Value> &addr,
                                   std::string name) {
    std::shared_ptr<Load> load(
        new Load(parent_block, std::dynamic_pointer_cast<PointerType>(addr->get_type())->get_reference_type(), name));
    load->add_operand(addr);
    addr->add_user(load);
    return load;
}

std::shared_ptr<Store> Store::create(const std::shared_ptr<BasicBlock> &parent_block,
                                     const std::shared_ptr<Value> &val,
                                     const std::shared_ptr<Value> &addr,
                                     std::string name) {
    std::shared_ptr<Store> store(new Store(parent_block, name));
    store->add_operand(val);
    store->add_operand(addr);
    val->add_user(store);
    addr->add_user(store);
    return store;
}

std::shared_ptr<ICmp> ICmp::create(const std::shared_ptr<BasicBlock> &parent_block,
                                   ICmpType cmp_type,
                                   const std::shared_ptr<Value> &left,
                                   const std::shared_ptr<Value> &right,
                                   std::string name) {
    assert(left->get_type() == right->get_type());
    assert(left->get_type()->get_type_id() == Type::TypeID::INTEGER_ID);
    std::shared_ptr<ICmp> icmp(new ICmp(parent_block, cmp_type, name));
    icmp->add_operand(left);
    icmp->add_operand(right);
    left->add_user(icmp);
    right->add_user(icmp);
    return icmp;
}

std::shared_ptr<FCmp> FCmp::create(const std::shared_ptr<BasicBlock> &parent_block,
                                   FCmpType cmp_type,
                                   const std::shared_ptr<Value> &left,
                                   const std::shared_ptr<Value> &right,
                                   std::string name) {
    assert(left->get_type() == right->get_type());
    assert(left->get_type()->get_type_id() == Type::TypeID::FLOAT_ID);
    std::shared_ptr<FCmp> fcmp(new FCmp(parent_block, cmp_type, name));
    fcmp->add_operand(left);
    fcmp->add_operand(right);
    left->add_user(fcmp);
    right->add_user(fcmp);
    return fcmp;
}

std::shared_ptr<Call> Call::create(const std::shared_ptr<BasicBlock> &parent_block,
                                   const std::shared_ptr<Function> &function,
                                   const std::vector<std::shared_ptr<Value>> &args,
                                   std::string name) {
    std::shared_ptr<Call> call(
        new Call(parent_block, std::dynamic_pointer_cast<FunctionType>(function->get_type())->get_return_type(), name));
    call->add_operand(function);
    function->add_user(call);
    for (const auto &arg : args) {
        call->add_operand(arg);
        arg->add_user(call);
    }
    return call;
}

std::shared_ptr<Getelementptr> Getelementptr::create(const std::shared_ptr<BasicBlock> &parent_block,

                                                     const std::shared_ptr<Value> &ptr,
                                                     const std::vector<std::shared_ptr<Value>> &indexes,
                                                     std::string name) {
    auto gep_type = ptr->get_type();
    for (const auto &index : indexes) {
        if (gep_type->get_type_id() == Type::TypeID::POINTER_ID) {
            gep_type = std::dynamic_pointer_cast<PointerType>(gep_type)->get_reference_type();
        } else if (gep_type->get_type_id() == Type::TypeID::ARRAY_ID) {
            gep_type = std::dynamic_pointer_cast<ArrayType>(gep_type)->get_element_type();
        } else {
            __builtin_unreachable();
        }
    }
    auto gep = std::shared_ptr<Getelementptr>(new Getelementptr(parent_block, PointerType::get(gep_type), name));
    gep->add_operand(ptr);
    ptr->add_user(gep);
    for (const auto &index : indexes) {
        gep->add_operand(index);
        index->add_user(gep);
    }
    return gep;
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

std::string Load::to_string() const {
    auto addr = operands[0];
    return name + " = load " +
           std::dynamic_pointer_cast<PointerType>(addr->get_type())->get_reference_type()->to_string() + ", " +
           type->to_string() + " " + addr->get_name();
}

std::string Store::to_string() const {
    auto val = operands[0];
    auto addr = operands[1];
    return "store " + val->get_type()->to_string() + " " + val->get_name() + ", " + addr->get_type()->to_string() +
           " " + addr->get_name();
}

std::string ICmp::to_string() const {
    const static std::unordered_map<ICmpType, std::string> icmp_type_to_string_map = {{ICmpType::EQ, "eq"},
                                                                                      {ICmpType::NE, "ne"},
                                                                                      {ICmpType::UGT, "ugt"},
                                                                                      {ICmpType::UGE, "uge"},
                                                                                      {ICmpType::ULT, "ult"},
                                                                                      {ICmpType::ULE, "ule"},
                                                                                      {ICmpType::SGT, "sgt"},
                                                                                      {ICmpType::SGE, "sge"},
                                                                                      {ICmpType::SLT, "slt"},
                                                                                      {ICmpType::SLE, "sle"}};
    return name + " = " + "icmp " + icmp_type_to_string_map.at(cmp_type) + " " + operands[0]->get_type()->to_string() +
           " " + operands[0]->get_name() + ", " + operands[1]->get_name();
}

std::string FCmp::to_string() const {
    const static std::unordered_map<FCmpType, std::string> fcmp_type_to_string_map = {{FCmpType::OEQ, "oeq"},
                                                                                      {FCmpType::OGT, "ogt"},
                                                                                      {FCmpType::OGE, "oge"},
                                                                                      {FCmpType::OLT, "olt"},
                                                                                      {FCmpType::OLE, "ole"},
                                                                                      {FCmpType::ONE, "one"},
                                                                                      {FCmpType::ORD, "ord"},
                                                                                      {FCmpType::UEQ, "ueq"},
                                                                                      {FCmpType::UGT, "ugt"},
                                                                                      {FCmpType::UGE, "uge"},
                                                                                      {FCmpType::ULT, "ult"},
                                                                                      {FCmpType::ULE, "ule"},
                                                                                      {FCmpType::UNE, "une"},
                                                                                      {FCmpType::UNO, "uno"}};
    return name + " = " + "fcmp " + fcmp_type_to_string_map.at(cmp_type) + " " + operands[0]->get_type()->to_string() +
           " " + operands[0]->get_name() + ", " + operands[1]->get_name();
}

std::string Call::to_string() const {
    std::string res = type == VoidType::get() ? "call " : name + " = ";
    res += type->to_string() + " " + operands[0]->get_name() + "(";
    for (size_t i = 1; i < operands.size(); i++) {
        res += operands[i]->get_type()->to_string() + " " + operands[i]->get_name();
        if (i != operands.size() - 1) res += ", ";
    }
    res += ")";
    return res;
}

}  // namespace ir

// implementation for other method
namespace ir {
constexpr bool Br::is_cond_branch() const { return operands.size() == 3; }

ICmp::ICmpType operator~(ICmp::ICmpType cmp_type) {
    using ICmpType = ICmp::ICmpType;
    switch (cmp_type) {
        case ICmpType::EQ:
            return ICmpType::NE;
        case ICmpType::NE:
            return ICmpType::EQ;
        case ICmpType::UGT:
            return ICmpType::ULE;
        case ICmpType::UGE:
            return ICmpType::ULT;
        case ICmpType::ULT:
            return ICmpType::UGE;
        case ICmpType::ULE:
            return ICmpType::UGT;
        case ICmpType::SGT:
            return ICmpType::SLE;
        case ICmpType::SGE:
            return ICmpType::SLT;
        case ICmpType::SLT:
            return ICmpType::SGE;
        case ICmpType::SLE:
            return ICmpType::SGT;
        default:
            throw std::runtime_error("invalid ICmpType");
    }
}

FCmp::FCmpType operator~(FCmp::FCmpType cmp_type) {
    using FCmpType = FCmp::FCmpType;
    switch (cmp_type) {
        case FCmpType::OEQ:
            return FCmpType::ONE;
        case FCmpType::OGT:
            return FCmpType::ORD;
        case FCmpType::OGE:
            return FCmpType::OLT;
        case FCmpType::OLT:
            return FCmpType::OGE;
        case FCmpType::OLE:
            return FCmpType::OGE;
        case FCmpType::ONE:
            return FCmpType::OEQ;
        case FCmpType::ORD:
            return FCmpType::OGT;
        case FCmpType::UEQ:
            return FCmpType::UNE;
        case FCmpType::UGT:
            return FCmpType::UNO;
        case FCmpType::UGE:
            return FCmpType::ULT;
        case FCmpType::ULT:
            return FCmpType::UGE;
        case FCmpType::ULE:
            return FCmpType::UGE;
        case FCmpType::UNE:
            return FCmpType::UEQ;
        case FCmpType::UNO:
            return FCmpType::UGT;
        default:
            throw std::runtime_error("invalid FCmpType");
    }
}

}  // namespace ir
