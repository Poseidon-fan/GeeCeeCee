#ifndef GEECEECEE_OPT_OPT_UTIL_HPP
#define GEECEECEE_OPT_OPT_UTIL_HPP

#include <memory>

#include "ir/mod.hpp"
namespace opt::util {

extern void remove_basic_block(const std::shared_ptr<ir::BasicBlock> &);
extern void remove_instruction(const std::shared_ptr<ir::Instruction> &);
void substitute_for_phi(std::shared_ptr<ir::Phi> phi,
                        std::shared_ptr<ir::BasicBlock> basic_block,
                        std::shared_ptr<ir::Value> new_value);
extern ir::InstructionNode substitute(const std::shared_ptr<ir::Instruction> &, const std::shared_ptr<ir::Value> &);
void replace_all_uses_with(std::shared_ptr<ir::Value>, std::shared_ptr<ir::Value>);
std::string gen_phi_name();
}  // namespace opt::util

#endif  // GEECEECEE_OPT_OPT_UTIL_HPP
