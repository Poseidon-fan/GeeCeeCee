#ifndef GEECEECEE_IR_VALUE_HPP
#define GEECEECEE_IR_VALUE_HPP
#include <memory>
#include <string>
#include <vector>

#include "type.hpp"
namespace ir {
class Value;
class User;
class Function;
class Argument;
class GlobalVariable;
class BasicBlock;
class Instruction;
class Constant;

class Value : public std::enable_shared_from_this<Value> {
public:
    virtual std::string to_string() const = 0;
    explicit Value(const std::shared_ptr<Type> &type, std::string name = "")
        : id(generate_id()), name(std::move(name)), type(type) {}
    virtual ~Value() = default;

protected:
    int id;
    std::string name;
    std::shared_ptr<Type> type;
    std::vector<std::weak_ptr<User>> users;

private:
    static int generate_id();
};

class User : public Value {
public:
    User(const std::shared_ptr<Type> &type, std::string name = "") : Value(type, std::move(name)) {}

protected:
    std::vector<std::shared_ptr<Value>> operands;
};

class Instruction : public User {
public:
    enum class InstructionType {
        RET,
    } ins_type;
    std::weak_ptr<BasicBlock> parent;

protected:
    Instruction(const std::shared_ptr<Type> &type,
                InstructionType ins_type,
                const std::shared_ptr<BasicBlock> &parent,
                const std::string &name = "")
        : User(type, name), ins_type(ins_type), parent(parent) {}
};

}  // namespace ir

#endif