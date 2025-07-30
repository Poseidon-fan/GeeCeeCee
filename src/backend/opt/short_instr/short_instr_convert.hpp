#pragma once

#include "backend/riscv/rv_module.hpp"
#include "backend/riscv/rv_function.hpp"
#include "backend/riscv/rv_basic_block.hpp"
#include "backend/riscv/rv_instruction.hpp"
#include "backend/riscv/rv_operand.hpp"

namespace backend::opt::short_instr {

class ShortInstrConvert {
public:
    static void run(backend::riscv::RVModule* module);
    
private:
    static bool check_reg_range(backend::riscv::RVReg* reg);
    static void convert(backend::riscv::RVBasicBlock* block);
};

} // namespace backend::opt::short_instr 