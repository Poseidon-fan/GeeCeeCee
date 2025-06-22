#include "value.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <ostream>
#include <string>
#include <unordered_map>

#include "type.hpp"
namespace ir {

const std::string VAR_NAME_PREFIX = "%var_";
const std::string BASICBLOCK_NAME_PREFIX = "block_";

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

using InstructionType = Instruction::InstructionType;
const std::unordered_map<InstructionType, std::string> INS_TYPE_TO_STRING_MAP = {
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
    os << INS_TYPE_TO_STRING_MAP.at(type);
    return os;
}

}  // namespace ir

namespace ir {
void Function::add_arguments(std::list<std::shared_ptr<Argument>> arguments) {
    this->arguments.insert(this->arguments.end(), arguments.begin(), arguments.end());
}
void Function::add_basic_block(const std::shared_ptr<BasicBlock> &basic_block) { basic_blocks.push_back(basic_block); }

std::string Function::to_string() const {
    std::string res = "define ";
    res += std::dynamic_pointer_cast<FunctionType>(type)->get_return_type()->to_string();
    res += " @" + name + "(";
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
    // TODO
    return "global variable todo !";
}

std::string Argument::to_string() const { return type->to_string() + " " + name; }

std::string BasicBlock::to_string() const {
    std::string res = BASICBLOCK_NAME_PREFIX + name + ":\n";
    for (const auto &ins : instructions) {
        res += "\t" + ins->to_string() + "\n";
    }
    return res;
}

std::string ConstantInt::to_string() const {
    std::string res = "constant ";
    res += type->to_string();
    res += " " + std::to_string(val);
    return res;
}

}  // namespace ir
