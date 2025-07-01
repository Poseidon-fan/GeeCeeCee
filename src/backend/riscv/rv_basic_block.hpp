#ifndef GEECEECEE_RV_BASIC_BLOCK_HPP
#define GEECEECEE_RV_BASIC_BLOCK_HPP

#pragma once
#include <memory>
#include <string>
#include <vector>
#include "rv_instruction.hpp"

namespace backend::riscv {

class RVBasicBlock : public std::enable_shared_from_this<RVBasicBlock> {
public:
    using Ptr = std::shared_ptr<RVBasicBlock>;
    static Ptr create(std::string label = "");

    void add_inst(const RVInstPtr& inst) { instructions.push_back(inst); }
    const auto& get_insts() const { return instructions; }

    std::string to_string() const; // label:\n  inst\n  inst\n

private:
    explicit RVBasicBlock(std::string l) : name(std::move(l)) {}
    std::string                name;
    std::vector<RVInstPtr>     instructions;
};

} // namespace backend::riscv


#endif
