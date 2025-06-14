#ifndef GEECEECEE_IR_INSTRUCTION_HPP
#define GEECEECEE_IR_INSTRUCTION_HPP
#include <memory>
#include <string>

#include "type.hpp"
#include "value.hpp"
namespace ir {
class Ret : public Instruction {
public:
    inline static std::shared_ptr<Ret> create(const std::shared_ptr<BasicBlock> &parent_block,
                                              std::shared_ptr<Value> &val,
                                              std::string name = "");
    inline static std::shared_ptr<Ret> create(const std::shared_ptr<BasicBlock> &parent_block, std::string name = "");

private:
    explicit Ret(const std::shared_ptr<BasicBlock> &parent_block, std::shared_ptr<Value> &val, std::string name = "")
        : Instruction(val->get_type(), InstructionType::RET, parent_block, name), is_void(false) {}
    explicit Ret(const std::shared_ptr<BasicBlock> &parent_block, std::string name = "")
        : Instruction(VoidType::get(), InstructionType::RET, parent_block, name), is_void(true) {}

private:
    bool is_void;
};
}  // namespace ir
#endif