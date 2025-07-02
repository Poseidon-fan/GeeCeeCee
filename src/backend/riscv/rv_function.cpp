#include "rv_function.hpp"
#include "rv_instruction.hpp"
#include "rv_operand.hpp"
#include "rv_reg_info.hpp"
#include <utility>

namespace backend::riscv {

RVFunction::Ptr RVFunction::create(std::string name) {
    return Ptr(new RVFunction(std::move(name)));
}

RVFunction::RVFunction(std::string name) : name(std::move(name)) {}

RVBasicBlock::Ptr RVFunction::new_block(const std::string& name) {
    auto block = RVBasicBlock::create(name);
    blocks.push_back(block);
    return block;
}

std::string RVFunction::to_string() const {
    std::string ret;
    ret += ".globl " + name + "\n";
    ret += name + ":\n";

    // Prologue
    auto sp = reg_info::get_sp();
    auto ra = reg_info::get_ra();
    // 16-byte alignment
    int real_stack_size = (stack_size + 15) / 16 * 16;
    if (real_stack_size > 0) {
        ret += "\taddi\tsp, sp, " + std::to_string(-real_stack_size) + "\n";
        // save return address
        ret += "\tsw\tra, " + std::to_string(real_stack_size - 4) + "(sp)\n";
    }

    for (const auto& block : blocks) {
        ret += block->to_string();
    }
    
    // Epilogue will be handled by the return instruction translation
    return ret;
}

int RVFunction::alloc_stack(int size) {
    int old_size = stack_size;
    stack_size += size;
    return old_size;
}

void RVFunction::add_virtual_register(std::shared_ptr<RVVirtualRegister> vir_reg) {
    virtual_registers.push_back(std::move(vir_reg));
}

} // namespace backend::riscv 