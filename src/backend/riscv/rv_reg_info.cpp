#include "rv_reg_info.hpp"
#include <stdexcept>

namespace backend::riscv::reg_info {

RVRegister::Ptr get_zero() { return RVRegister::create(0); }
RVRegister::Ptr get_ra() { return RVRegister::create(1); }
RVRegister::Ptr get_sp() { return RVRegister::create(2); }
RVRegister::Ptr get_gp() { return RVRegister::create(3); }
RVRegister::Ptr get_tp() { return RVRegister::create(4); }

RVRegister::Ptr get_arg_reg(int index) {
    if (index < 0 || index > 7) {
        throw std::out_of_range("Argument register index must be between 0 and 7");
    }
    // a0-a7 are x10-x17
    return RVRegister::create(10 + index);
}

RVRegister::Ptr get_float_arg_reg(int index) {
    if (index < 0 || index > 7) {
        throw std::out_of_range("Float argument register index must be between 0 and 7");
    }
    // fa0-fa7 are f10-f17
    return RVRegister::create(10 + index, "fa" + std::to_string(index));
}

bool is_caller_saved(int phys_id) {
    // ra (x1)
    if (phys_id == 1) return true;
    // t0-t2 (x5-x7)
    if (phys_id >= 5 && phys_id <= 7) return true;
    // a0-a7 (x10-x17)
    if (phys_id >= 10 && phys_id <= 17) return true;
    // t3-t6 (x28-x31)
    if (phys_id >= 28 && phys_id <= 31) return true;
    return false;
}

bool is_callee_saved(int phys_id) {
    // s0-s1 (x8-x9)
    if (phys_id >= 8 && phys_id <= 9) return true;
    // s2-s11 (x18-x27)
    if (phys_id >= 18 && phys_id <= 27) return true;
    return false;
}

bool is_float_caller_saved(int phys_id) {
    // ft0-ft7 (f0-f7)
    if (phys_id >= 0 && phys_id <= 7) return true;
    // fa0-fa7 (f10-f17)
    if (phys_id >= 10 && phys_id <= 17) return true;
    // ft8-ft11 (f28-f31)
    if (phys_id >= 28 && phys_id <= 31) return true;
    return false;
}

bool is_float_callee_saved(int phys_id) {
    // fs0-fs1 (f8-f9)
    if (phys_id >= 8 && phys_id <= 9) return true;
    // fs2-fs11 (f18-f27)
    if (phys_id >= 18 && phys_id <= 27) return true;
    return false;
}

} // namespace backend::riscv::reg_info 