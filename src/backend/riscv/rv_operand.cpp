#include "rv_operand.hpp"
#include <array>

namespace backend::riscv {

// RISC-V寄存器名称映射
static const std::array<std::string, 32> REGISTER_NAMES = {
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0", "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"
};

/* -------- Register -------- */
RVRegister::Ptr RVRegister::create(int phys_id, std::string alias) {
    return Ptr(new RVRegister(phys_id, std::move(alias)));
}

RVRegister::RVRegister(int id, std::string alias) : phys_id(id), nick(std::move(alias)) {}

std::string RVRegister::to_string() const {
    if (!nick.empty()) {
        return nick;
    }
    
    if (phys_id >= 0 && phys_id < 32) {
        return REGISTER_NAMES[phys_id];
    }
    
    return "x" + std::to_string(phys_id);
}

/* -------- Immediate -------- */
RVImmediate::Ptr RVImmediate::create(long long val) {
    return Ptr(new RVImmediate(val));
}

std::string RVImmediate::to_string() const {
    return std::to_string(val);
}

/* -------- Label -------- */
RVLabel::Ptr RVLabel::create(std::string name) {
    return Ptr(new RVLabel(std::move(name)));
}

} // namespace backend::riscv 