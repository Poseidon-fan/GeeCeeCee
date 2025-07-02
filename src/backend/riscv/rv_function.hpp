#ifndef GEECEECEE_RV_FUNCTION_HPP
#define GEECEECEE_RV_FUNCTION_HPP

#pragma once
#include <memory>
#include <string>
#include <vector>
#include <list>
#include "rv_basic_block.hpp"

namespace backend::riscv {

class RVFunction {
public:
    using Ptr = std::shared_ptr<RVFunction>;

    static Ptr create(std::string name);
    std::string to_string() const;

    RVBasicBlock::Ptr new_block(const std::string& name);
    const std::string& get_name() const { return name; }
    const std::list<RVBasicBlock::Ptr>& get_blocks() const { return blocks; }
    
    int alloc_stack(int size);
    int get_stack_size() const { return stack_size; }

private:
    explicit RVFunction(std::string name);

    std::string name;
    std::list<RVBasicBlock::Ptr> blocks;
    int stack_size = 0;
};

} // namespace backend::riscv


#endif
