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

class Value {
public:
    std::shared_ptr<Type> get_type() { return type; }

    void add_user(std::shared_ptr<User> user);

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
    void add_operand(std::shared_ptr<Value> operand);

public:
    explicit User(const std::shared_ptr<Type> &type, std::string name = "") : Value(type, std::move(name)) {}

protected:
    std::vector<std::shared_ptr<Value>> operands;
};

class Function : public User {
public:
    Function(const std::shared_ptr<Type> &type, std::string name = "") : User(type, std::move(name)) {}

private:
    std::vector<std::shared_ptr<Argument>> arguments;
    std::vector<std::shared_ptr<BasicBlock>> basic_blocks;
};

class GlobalVariable : public User {
public:
    explicit GlobalVariable(const std::shared_ptr<Type> &type,
                            const std::shared_ptr<Constant> &init_value,
                            bool is_const,
                            std::string name = "")
        : User(type, std::move(name)), init_value(init_value), is_const(is_const) {}

private:
    std::shared_ptr<Constant> init_value;
    bool is_const;
};

class Argument : public Value {
public:
    void set_parent(std::shared_ptr<Function> parent_func) { this->parent_func = parent_func; }
    explicit Argument(const std::shared_ptr<Type> &type, std::string name = "") : Value(type, std::move(name)) {}

private:
    std::weak_ptr<Function> parent_func;
};

class BasicBlock : public Value {
public:
    explicit BasicBlock(const std::shared_ptr<Type> &type, std::string name = "") : Value(type, std::move(name)) {}

private:
    std::vector<std::shared_ptr<Instruction>> instructions;
};

class Instruction : public User {
public:
    enum class InstructionType {
        RET,
    } ins_type;
    std::weak_ptr<BasicBlock> parent_block;

protected:
    explicit Instruction(const std::shared_ptr<Type> &type,
                         InstructionType ins_type,
                         const std::shared_ptr<BasicBlock> &parent,
                         const std::string &name = "")
        : User(type, name), ins_type(ins_type), parent_block(parent) {}
};

class Constant : public Value {
public:
    explicit Constant(const std::shared_ptr<Type> &type, std::string name) : Value(type, std::move(name)) {}
};

class ConstantInt : public Constant {
public:
    ConstantInt(const std::shared_ptr<Type> &type, int val, std::string name = "")
        : Constant(type, std::move(name)), val(val) {}

private:
    int val;
};

class ConstantFloat : public Constant {
public:
    ConstantFloat(const std::shared_ptr<Type> &type, float val, std::string name = "")
        : Constant(type, std::move(name)), val(val) {}

private:
    float val;
};

class ConstantArray : public Constant {
public:
    ConstantArray(const std::shared_ptr<Type> &type, std::vector<std::shared_ptr<Constant>> vals, std::string name = "")
        : Constant(type, std::move(name)), vals(std::move(vals)) {}

private:
    std::vector<std::shared_ptr<Constant>> vals;
};

}  // namespace ir

#endif