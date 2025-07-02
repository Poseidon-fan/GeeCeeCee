#include "rv_operand.hpp"

#include <array>
#include <cstring>
#include <utility>

#include "ir/value.hpp"
#include "rv_global_var.hpp"
#include "rv_instruction.hpp"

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

RVRegister::RVRegister(int id, std::string alias)
    : phys_id(id), nick(std::move(alias)) {}

std::string RVRegister::to_string() const {
    if (!nick.empty()) {
        return nick;
    }
    
    if (phys_id >= 0 && phys_id < 32) {
        return REGISTER_NAMES[phys_id];
    }
    
    return "x" + std::to_string(phys_id);
}

void RVRegister::add_use(const std::shared_ptr<RVInstruction>& inst) {
    uses.emplace_back(inst);
}

void RVRegister::remove_use(const std::shared_ptr<RVInstruction>& inst) {
    auto it = std::remove_if(uses.begin(), uses.end(), // todo:check
        [&](const std::weak_ptr<RVInstruction>& weak_inst) {
            return weak_inst.expired() || weak_inst.lock() == inst;
        });
    uses.erase(it, uses.end());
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

// 报错
// std::string RVGlobalVar::printAsm() const {
//     std::string ret = "";
//     auto init = dynamic_cast<ConstantData*>(gv->getOperand(0));
//     if (init->isZoreinit()) {
//         ret += ".zero\t4\n";
//     } else {
//         if (gv->getValueType()->isFloatTy()) {
//             auto f_val = dynamic_cast<ConstantFP *>(gv->getOperand(0))->getVal();
//             int i_val;
//             memcpy(&i_val, &f_val, sizeof(int));
//             ret += ".word\t" + std::to_string(i_val) + "\n";
//         } else {
//             ret += ".word\t" + std::to_string(init->getVal()) + "\n";
//         }
//     }
//     return ret;
// }

/* -------- Symbol Address Parts -------- */
RVHi::Ptr RVHi::create(std::string name) {
    return Ptr(new RVHi(std::move(name)));
}

std::string RVHi::to_string() const {
    return "%hi(" + name + ")";
}

RVLo::Ptr RVLo::create(std::string name) {
    return Ptr(new RVLo(std::move(name)));
}

std::string RVLo::to_string() const {
    return "%lo(" + name + ")";
}

/* -------- Stack Location -------- */
RVStk::Ptr RVStk::create(int offset) {
    return Ptr(new RVStk(offset));
}

std::string RVStk::to_string() const {
    return std::to_string(offset) + "(sp)";
}

} // namespace backend::riscv 