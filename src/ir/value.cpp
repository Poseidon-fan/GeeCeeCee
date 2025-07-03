#include "value.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <ostream>
#include <string>
#include <unordered_map>

#include "type.hpp"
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

void Value::remove_user(const std::shared_ptr<User> &user) {
    users.erase(std::remove_if(users.begin(),
                               users.end(),
                               [&user](const std::weak_ptr<User> &u) {
                                   auto locked = u.lock();
                                   return !locked || locked == user;
                               }),
                users.end());
}

void Function::add_basic_block(const std::shared_ptr<BasicBlock> &basic_block) {
    basic_blocks.push_back(basic_block);
    basic_block->node = std::prev(basic_blocks.end());
}

void Function::add_basic_blocks(std::list<std::shared_ptr<BasicBlock>> &&basic_blocks_to_add) {
    auto old_size = basic_blocks.size();
    this->basic_blocks.splice(this->basic_blocks.end(), std::move(basic_blocks_to_add));

    // Set node iterators for newly added basic blocks
    auto it = basic_blocks.begin();
    std::advance(it, old_size);
    for (; it != basic_blocks.end(); ++it) {
        (*it)->node = it;
    }
}

void BasicBlock::add_instructions(std::list<std::shared_ptr<Instruction>> &&instructions_to_add) {
    auto old_size = instructions.size();
    this->instructions.splice(this->instructions.end(), std::move(instructions_to_add));

    // Set node iterators for newly added instructions
    auto it = instructions.begin();
    std::advance(it, old_size);
    for (; it != instructions.end(); ++it) {
        (*it)->node = it;
    }
}

using InstructionType = Instruction::InstructionType;
const std::unordered_map<InstructionType, std::string> BINARY_INS_TYPE_TO_STRING_MAP = {
    {InstructionType::RET, "ret"},
    {InstructionType::BR, "br"},
    {InstructionType::ADD, "add"},
    {InstructionType::SUB, "sub"},
    {InstructionType::MUL, "mul"},
    {InstructionType::UDIV, "udiv"},
    {InstructionType::SDIV, "sdiv"},
    {InstructionType::UREM, "urem"},
    {InstructionType::SREM, "srem"},
    {InstructionType::FADD, "fadd"},
    {InstructionType::FSUB, "fsub"},
    {InstructionType::FMUL, "fmul"},
    {InstructionType::FDIV, "fdiv"},
    {InstructionType::FREM, "frem"},
    {InstructionType::SHL, "shl"},
    {InstructionType::LSHR, "lshr"},
    {InstructionType::ASHR, "ashr"},
    {InstructionType::AND, "and"},
    {InstructionType::OR, "or"},
    {InstructionType::XOR, "xor"},
    {InstructionType::FNEG, "fneg"},
    {InstructionType::ALLOCA, "alloca"},
    {InstructionType::LOAD, "load"},
    {InstructionType::STORE, "store"},
    {InstructionType::GETELEMENTPTR, "getelementptr"},
    {InstructionType::TRUNC, "trunc"},
    {InstructionType::ZEXT, "zext"},
    {InstructionType::SEXT, "sext"},
    {InstructionType::FPTOUI, "fptoui"},
    {InstructionType::FPTOSI, "fptosi"},
    {InstructionType::UITOFP, "uitofp"},
    {InstructionType::SITOFP, "sitofp"},
    {InstructionType::ICMP, "icmp"},
    {InstructionType::FCMP, "fcmp"},
    {InstructionType::PHI, "phi"},
    {InstructionType::SELECT, "select"},
    {InstructionType::CALL, "call"},
    {InstructionType::MEMSET, "memset"}};

std::ostream &operator<<(std::ostream &os, const InstructionType &type) {
    os << BINARY_INS_TYPE_TO_STRING_MAP.at(type);
    return os;
}

const std::unordered_map<InstructionType, std::string> CONVERSION_INS_TYPE_TO_STRING_MAP = {
    {InstructionType::TRUNC, "trunc"},
    {InstructionType::ZEXT, "zext"},
    {InstructionType::SEXT, "sext"},
    {InstructionType::BITCAST, "bitcast"},
    {InstructionType::FPTOUI, "fptoui"},
    {InstructionType::FPTOSI, "fptosi"},
    {InstructionType::UITOFP, "uitofp"},
    {InstructionType::SITOFP, "sitofp"}};
}  // namespace ir

// libray functions
namespace ir {
std::shared_ptr<Function> Function::getint =
    std::make_shared<Function>(FunctionType::get(IntegerType::get(32), {}), "@getint");
std::shared_ptr<Function> Function::getch =
    std::make_shared<Function>(FunctionType::get(IntegerType::get(32), {}), "@getch");
std::shared_ptr<Function> Function::getfloat =
    std::make_shared<Function>(FunctionType::get(FloatType::get(), {}), "@getfloat");
std::shared_ptr<Function> Function::getarray = std::make_shared<Function>(
    FunctionType::get(IntegerType::get(32), {PointerType::get(IntegerType::get(32))}), "@getarray");
std::shared_ptr<Function> Function::getfarray = std::make_shared<Function>(
    FunctionType::get(IntegerType::get(32), {PointerType::get(FloatType::get())}), "@getfarray");
std::shared_ptr<Function> Function::putint =
    std::make_shared<Function>(FunctionType::get(VoidType::get(), {IntegerType::get(32)}), "@putint");
std::shared_ptr<Function> Function::putch =
    std::make_shared<Function>(FunctionType::get(VoidType::get(), {IntegerType::get(32)}), "@putch");
std::shared_ptr<Function> Function::putfloat =
    std::make_shared<Function>(FunctionType::get(VoidType::get(), {FloatType::get()}), "@putfloat");
std::shared_ptr<Function> Function::putarray = std::make_shared<Function>(
    FunctionType::get(VoidType::get(), {IntegerType::get(32), PointerType::get(IntegerType::get(32))}), "@putarray");
std::shared_ptr<Function> Function::putfarray = std::make_shared<Function>(
    FunctionType::get(VoidType::get(), {IntegerType::get(32), PointerType::get(FloatType::get())}), "@putfarray");
std::shared_ptr<Function> Function::starttime =
    std::make_shared<Function>(FunctionType::get(VoidType::get(), {IntegerType::get(32)}), "@_sysy_starttime");
std::shared_ptr<Function> Function::stoptime =
    std::make_shared<Function>(FunctionType::get(VoidType::get(), {IntegerType::get(32)}), "@_sysy_stoptime");
}  // namespace ir

namespace ir {

std::string Function::to_string() const {
    std::string res = "define ";
    res += std::dynamic_pointer_cast<FunctionType>(type)->get_return_type()->to_string();
    res += " " + name + "(";
    for (size_t i = 0; i < arguments.size(); i++) {
        res += arguments[i]->to_string();
        if (i != arguments.size() - 1) {
            res += ", ";
        }
    }
    res += ") {\n";
    for (const auto &basic_block : basic_blocks) {
        res += basic_block->to_string();
    }
    res += "}\n\n";
    return res;
}

std::string GlobalVariable::to_string() const {
    auto ptr = std::dynamic_pointer_cast<PointerType>(type);
    auto ref_type = std::dynamic_pointer_cast<PointerType>(type)->get_reference_type();
    if (ref_type->get_type_id() == Type::TypeID::ARRAY_ID) {
        // Array global var
        std::string res = name + " = global " + ref_type->to_string() + " ";
        auto array_type = std::dynamic_pointer_cast<ArrayType>(ref_type);
        auto array_init = std::dynamic_pointer_cast<ConstantArray>(init_value);
        if (!array_init) {
            return res + "zeroinitializer";
        }
        res += "[";
        for (int i = 0; i < array_type->get_size(); i++) {
            res += array_type->get_element_type()->to_string();
            if (static_cast<size_t>(i) >= array_init->get_vals().size()) {
                res += " zeroinitializer";
            } else {
                res += " " + array_init->get_vals()[i]->to_string();
            }
            if (i != array_type->get_size() - 1) {
                res += ", ";
            }
        }
        return res += "]";
    }

    return name + " = global " + ref_type->to_string() + " " + (init_value ? init_value->to_string() : "0");
}

std::string ConstantArray::to_string() const {
    std::string res = "[";
    for (int i = 0; i < std::dynamic_pointer_cast<ArrayType>(type)->get_size(); i++) {
        res += std::dynamic_pointer_cast<ArrayType>(type)->get_element_type()->to_string();
        res += " ";
        if (static_cast<size_t>(i) >= vals.size()) {
            res += std::dynamic_pointer_cast<ArrayType>(type)->get_element_type() == FloatType::get() ? "0.0" : "0";
        } else {
            res += vals[i]->to_string();
        }
        if (i != std::dynamic_pointer_cast<ArrayType>(type)->get_size() - 1) res += ", ";
    }
    res += "]";
    return res;
}

std::string Argument::to_string() const { return type->to_string() + " " + name; }

void BasicBlock::remove_successor(const std::shared_ptr<BasicBlock> &successor_to_remove) {
    // clang-format off
    successors.erase(
        std::remove_if(successors.begin(), successors.end(),
            [&](const std::weak_ptr<BasicBlock> &weak_successor) {
                return weak_successor.expired() || weak_successor.lock() == successor_to_remove;
            }),
        successors.end()
    );
    // clang-format on
}

void BasicBlock::remove_predecessor(const std::shared_ptr<BasicBlock> &predecessor_to_remove) {
    // clang-format off
    predecessors.erase(
        std::remove_if(predecessors.begin(), predecessors.end(),
            [&](const std::weak_ptr<BasicBlock> &weak_predecessor) {
                return weak_predecessor.expired() || weak_predecessor.lock() == predecessor_to_remove;
            }),
        predecessors.end()
    );
    // clang-format on
}

bool BasicBlock::is_immediate_dominator_of(const std::shared_ptr<BasicBlock> &basic_block) {
    // strict dominance: dominator basic block must not be the dominated basic block itself
    if (this == basic_block.get()) {
        return false;
    }

    // immediate dominance: dominator basic block must be directly dominated by dominated basic block
    for (const auto &weak_dominated_basic_block : dominated) {
        auto dominated_basic_block = weak_dominated_basic_block.lock();
        if (dominated_basic_block.get() != this && dominated_basic_block != basic_block &&
            dominated_basic_block->dominates(basic_block)) {
            return false;
        }
    }

    return true;
}

std::string BasicBlock::to_string() const {
    std::string res = name + ":\n";
    for (const auto &ins : instructions) {
        res += "\t" + ins->to_string() + "\n";
    }
    return res;
}

}  // namespace ir

// Constant binary operator overload
namespace ir {
std::shared_ptr<Constant> ConstantInt::operator+(const Constant &other) const {
    if (other.get_type()->get_type_id() == Type::TypeID::INTEGER_ID) {
        return std::make_shared<ConstantInt>(IntegerType::get(32),
                                             this->val + dynamic_cast<const ConstantInt *>(&other)->get_val());
    } else if (other.get_type()->get_type_id() == Type::TypeID::FLOAT_ID) {
        return std::make_shared<ConstantFloat>(
            FloatType::get(), static_cast<float>(this->val) + dynamic_cast<const ConstantFloat *>(&other)->get_val());
    } else {
        __builtin_unreachable();
    }
}

std::shared_ptr<Constant> ConstantInt::operator-(const Constant &other) const {
    if (other.get_type()->get_type_id() == Type::TypeID::INTEGER_ID) {
        return std::make_shared<ConstantInt>(IntegerType::get(32),
                                             this->val - dynamic_cast<const ConstantInt *>(&other)->get_val());
    } else if (other.get_type()->get_type_id() == Type::TypeID::FLOAT_ID) {
        return std::make_shared<ConstantFloat>(
            FloatType::get(), static_cast<float>(this->val) - dynamic_cast<const ConstantFloat *>(&other)->get_val());
    } else {
        __builtin_unreachable();
    }
}

std::shared_ptr<Constant> ConstantInt::operator*(const Constant &other) const {
    if (other.get_type()->get_type_id() == Type::TypeID::INTEGER_ID) {
        return std::make_shared<ConstantInt>(IntegerType::get(32),
                                             this->val * dynamic_cast<const ConstantInt *>(&other)->get_val());
    } else if (other.get_type()->get_type_id() == Type::TypeID::FLOAT_ID) {
        return std::make_shared<ConstantFloat>(
            FloatType::get(), static_cast<float>(this->val) * dynamic_cast<const ConstantFloat *>(&other)->get_val());
    } else {
        __builtin_unreachable();
    }
}

std::shared_ptr<Constant> ConstantInt::operator/(const Constant &other) const {
    if (other.get_type()->get_type_id() == Type::TypeID::INTEGER_ID) {
        return std::make_shared<ConstantInt>(IntegerType::get(32),
                                             this->val / dynamic_cast<const ConstantInt *>(&other)->get_val());
    } else if (other.get_type()->get_type_id() == Type::TypeID::FLOAT_ID) {
        return std::make_shared<ConstantFloat>(
            FloatType::get(), static_cast<float>(this->val) / dynamic_cast<const ConstantFloat *>(&other)->get_val());
    } else {
        __builtin_unreachable();
    }
}

std::shared_ptr<Constant> ConstantInt::operator%(const Constant &other) const {
    if (other.get_type()->get_type_id() == Type::TypeID::INTEGER_ID) {
        return std::make_shared<ConstantInt>(IntegerType::get(32),
                                             this->val % dynamic_cast<const ConstantInt *>(&other)->get_val());
    } else {
        __builtin_unreachable();
    }
}

std::shared_ptr<Constant> ConstantInt::operator-() const {
    return std::make_shared<ConstantInt>(IntegerType::get(32), -this->val);
}

std::shared_ptr<Constant> ConstantFloat::operator+(const Constant &other) const {
    if (other.get_type()->get_type_id() == Type::TypeID::FLOAT_ID) {
        return std::make_shared<ConstantFloat>(FloatType::get(),
                                               this->val + dynamic_cast<const ConstantFloat *>(&other)->get_val());
    } else if (other.get_type()->get_type_id() == Type::TypeID::INTEGER_ID) {
        return std::make_shared<ConstantFloat>(
            FloatType::get(), this->val + static_cast<float>(dynamic_cast<const ConstantInt *>(&other)->get_val()));
    } else {
        __builtin_unreachable();
    }
}

std::shared_ptr<Constant> ConstantFloat::operator-(const Constant &other) const {
    if (other.get_type()->get_type_id() == Type::TypeID::FLOAT_ID) {
        return std::make_shared<ConstantFloat>(FloatType::get(),
                                               this->val - dynamic_cast<const ConstantFloat *>(&other)->get_val());
    } else if (other.get_type()->get_type_id() == Type::TypeID::INTEGER_ID) {
        return std::make_shared<ConstantFloat>(
            FloatType::get(), this->val - static_cast<float>(dynamic_cast<const ConstantInt *>(&other)->get_val()));
    } else {
        __builtin_unreachable();
    }
}

std::shared_ptr<Constant> ConstantFloat::operator*(const Constant &other) const {
    if (other.get_type()->get_type_id() == Type::TypeID::FLOAT_ID) {
        return std::make_shared<ConstantFloat>(FloatType::get(),
                                               this->val * dynamic_cast<const ConstantFloat *>(&other)->get_val());
    } else if (other.get_type()->get_type_id() == Type::TypeID::INTEGER_ID) {
        return std::make_shared<ConstantFloat>(
            FloatType::get(), this->val * static_cast<float>(dynamic_cast<const ConstantInt *>(&other)->get_val()));
    } else {
        __builtin_unreachable();
    }
}

std::shared_ptr<Constant> ConstantFloat::operator/(const Constant &other) const {
    if (other.get_type()->get_type_id() == Type::TypeID::FLOAT_ID) {
        return std::make_shared<ConstantFloat>(FloatType::get(),
                                               this->val / dynamic_cast<const ConstantFloat *>(&other)->get_val());
    } else if (other.get_type()->get_type_id() == Type::TypeID::INTEGER_ID) {
        return std::make_shared<ConstantFloat>(
            FloatType::get(), this->val / static_cast<float>(dynamic_cast<const ConstantInt *>(&other)->get_val()));
    } else {
        __builtin_unreachable();
    }
}

std::shared_ptr<Constant> ConstantFloat::operator-() const {
    return std::make_shared<ConstantFloat>(FloatType::get(), -this->val);
}

}  // namespace ir
