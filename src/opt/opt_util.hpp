#ifndef GEECEECEE_OPT_OPT_UTIL_HPP
#define GEECEECEE_OPT_OPT_UTIL_HPP

#include <memory>

#include "ir/mod.hpp"
#include "ir/value.hpp"
namespace opt::util {
extern void remove_all_operands(std::shared_ptr<ir::User> user);
extern ir::BasicBlockNode remove_basic_block(const std::shared_ptr<ir::BasicBlock> &);
extern ir::InstructionNode remove_instruction(const std::shared_ptr<ir::Instruction> &);
extern void remove_function(ir::Module *, const std::shared_ptr<ir::Function> &);
extern void substitute_operand(std::shared_ptr<ir::User>, size_t, std::shared_ptr<ir::Value>);
extern void substitute_operand(std::shared_ptr<ir::User>,
                               std::unordered_map<std::shared_ptr<ir::Value>, std::shared_ptr<ir::Value>> &);
extern ir::InstructionNode substitute(const std::shared_ptr<ir::Instruction> &, const std::shared_ptr<ir::Value> &);
extern void replace_all_uses_with(std::shared_ptr<ir::Value>, std::shared_ptr<ir::Value>);
extern void substitute_operand(std::shared_ptr<ir::User>, std::shared_ptr<ir::Value>, std::shared_ptr<ir::Value>);
extern void add_incoming(const std::shared_ptr<ir::Phi> &phi,
                         std::shared_ptr<ir::BasicBlock> block,
                         std::shared_ptr<ir::Value> value);
extern void remove_phi_block(std::shared_ptr<ir::Phi> phi, const std::shared_ptr<ir::BasicBlock> &block);
extern bool is_immediate_dominator_of(const std::shared_ptr<ir::BasicBlock> &self,
                                      const std::shared_ptr<ir::BasicBlock> &other);
}  // namespace opt::util

#endif  // GEECEECEE_OPT_OPT_UTIL_HPP
