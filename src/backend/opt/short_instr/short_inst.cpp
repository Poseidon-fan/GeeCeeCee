#include "opt/short_instr/short_inst.hpp"

namespace backend::opt::short_instr {

ShortInst::ShortInst(backend::riscv::RVBasicBlock* block) : backend::riscv::RVInstruction(block) {
}

// ShortAdd implementation
ShortInst::ShortAdd::ShortAdd(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* base_addr, backend::riscv::RVReg* addr) 
    : ShortInst(block), base_addr(base_addr), addr(addr) {
}

std::string ShortInst::ShortAdd::to_string() const {
    // TODO: 实现to_string
    return "";
}

// ShortMove implementation
ShortInst::ShortMove::ShortMove(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* dst, backend::riscv::RVReg* src) 
    : ShortInst(block), dst(dst), src(src) {
}

std::string ShortInst::ShortMove::to_string() const {
    // TODO: 实现to_string
    return "";
}

// LwSp implementation
ShortInst::LwSp::LwSp(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* rd, long offset) 
    : ShortInst(block), offset(offset), rd(rd) {
}

std::string ShortInst::LwSp::to_string() const {
    // TODO: 实现to_string
    return "";
}

// SwSp implementation
ShortInst::SwSp::SwSp(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* rd, long offset) 
    : ShortInst(block), offset(offset), rd(rd) {
}

std::string ShortInst::SwSp::to_string() const {
    // TODO: 实现to_string
    return "";
}

// ShortLi implementation
ShortInst::ShortLi::ShortLi(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* reg, long imm) 
    : ShortInst(block), reg(reg), imm(imm) {
}

std::string ShortInst::ShortLi::to_string() const {
    // TODO: 实现to_string
    return "";
}

// ShortLw implementation
ShortInst::ShortLw::ShortLw(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* base, backend::riscv::RVReg* reg, long offset) 
    : ShortInst(block), offset(offset), base(base), rd(reg) {
}

std::string ShortInst::ShortLw::to_string() const {
    // TODO: 实现to_string
    return "";
}

// ShortSw implementation
ShortInst::ShortSw::ShortSw(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* base, backend::riscv::RVReg* reg, long offset) 
    : ShortInst(block), offset(offset), base(base), rd(reg) {
}

std::string ShortInst::ShortSw::to_string() const {
    // TODO: 实现to_string
    return "";
}

// ShortAddi implementation
ShortInst::ShortAddi::ShortAddi(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* base_addr, long imm) 
    : ShortInst(block), base_addr(base_addr), imm(imm) {
}

std::string ShortInst::ShortAddi::to_string() const {
    // TODO: 实现to_string
    return "";
}

// ShortAddi16Sp implementation
ShortInst::ShortAddi16Sp::ShortAddi16Sp(backend::riscv::RVBasicBlock* block, long imm) 
    : ShortInst(block), imm(imm) {
}

std::string ShortInst::ShortAddi16Sp::to_string() const {
    // TODO: 实现to_string
    return "";
}

} // namespace backend::opt::short_instr 