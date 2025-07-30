#pragma once

#include "backend/riscv/rv_basic_block.hpp"
#include "backend/riscv/rv_instruction.hpp"
#include "backend/riscv/rv_operand.hpp"
#include <string>

namespace backend::opt::short_instr {

class ShortInst : public backend::riscv::RVInstruction {
public:
    ShortInst(backend::riscv::RVBasicBlock* block);
    
    class ShortAdd : public ShortInst {
    public:
        ShortAdd(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* base_addr, backend::riscv::RVReg* addr);
        std::string to_string() const override;
        
    private:
        backend::riscv::RVReg* base_addr;
        backend::riscv::RVReg* addr;
    };
    
    class ShortMove : public ShortInst {
    public:
        ShortMove(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* dst, backend::riscv::RVReg* src);
        std::string to_string() const override;
        
    private:
        backend::riscv::RVReg* dst;
        backend::riscv::RVReg* src;
    };
    
    class LwSp : public ShortInst {
    public:
        LwSp(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* rd, long offset);
        std::string to_string() const override;
        
    private:
        long offset;
        backend::riscv::RVReg* rd;
    };
    
    class SwSp : public ShortInst {
    public:
        SwSp(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* rd, long offset);
        std::string to_string() const override;
        
    private:
        long offset;
        backend::riscv::RVReg* rd;
    };
    
    class ShortLi : public ShortInst {
    public:
        ShortLi(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* reg, long imm);
        std::string to_string() const override;
        
    private:
        backend::riscv::RVReg* reg;
        long imm;
    };
    
    class ShortLw : public ShortInst {
    public:
        ShortLw(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* base, backend::riscv::RVReg* reg, long offset);
        std::string to_string() const override;
        
    private:
        long offset;
        backend::riscv::RVReg* base;
        backend::riscv::RVReg* rd;
    };
    
    class ShortSw : public ShortInst {
    public:
        ShortSw(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* base, backend::riscv::RVReg* reg, long offset);
        std::string to_string() const override;
        
    private:
        long offset;
        backend::riscv::RVReg* base;
        backend::riscv::RVReg* rd;
    };
    
    class ShortAddi : public ShortInst {
    public:
        ShortAddi(backend::riscv::RVBasicBlock* block, backend::riscv::RVReg* base_addr, long imm);
        std::string to_string() const override;
        
    private:
        backend::riscv::RVReg* base_addr;
        long imm;
    };
    
    class ShortAddi16Sp : public ShortInst {
    public:
        ShortAddi16Sp(backend::riscv::RVBasicBlock* block, long imm);
        std::string to_string() const override;
        
    private:
        long imm;
    };
};

} // namespace backend::opt::short_instr 