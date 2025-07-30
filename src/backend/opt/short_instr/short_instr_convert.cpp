#include "opt/short_instr/short_instr_convert.hpp"

namespace backend::opt::short_instr {

void ShortInstrConvert::run(backend::riscv::RVModule* module) {
    // TODO: 运行短指令转换
}

bool ShortInstrConvert::check_reg_range(backend::riscv::RVReg* reg) {
    // TODO: 检查寄存器范围
    return false;
}

void ShortInstrConvert::convert(backend::riscv::RVBasicBlock* block) {
    // TODO: 转换短指令
}

} // namespace backend::opt::short_instr 