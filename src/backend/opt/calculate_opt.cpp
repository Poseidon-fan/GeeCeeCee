#include "backend/opt/calculate_opt.hpp"

namespace backend::opt {

std::unordered_map<backend::riscv::RVReg*, long> CalculateOpt::re_to_int;

void CalculateOpt::run_before_ra(backend::riscv::RVModule* module) {
    // TODO: 在寄存器分配前运行计算优化
}

void CalculateOpt::run_aft_bin(backend::riscv::RVModule* module) {
    // TODO: 在块内联后运行
}

void CalculateOpt::seqz_branch_reverse(backend::riscv::RVBasicBlock* block) {
    // TODO: seqz分支反转
}

void CalculateOpt::sra_sll_to_and(backend::riscv::RVBasicBlock* block) {
    // TODO: sra sll转换为and
}

void CalculateOpt::addi_ls_to_ls_offset(backend::riscv::RVBasicBlock* block) {
    // TODO: addi+ls匹配成直接写的偏移
}

void CalculateOpt::useless_load_remove(backend::riscv::RVBasicBlock* block) {
    // TODO: 删除无用的load
}

void CalculateOpt::one_to_zero_beq(backend::riscv::RVBasicBlock* block) {
    // TODO: 1到0的beq转换
}

void CalculateOpt::add_zero_to_mv(backend::riscv::RVBasicBlock* block) {
    // TODO: 加零转换为mv
}

bool CalculateOpt::match_eq(backend::riscv::RVInstruction* now, backend::riscv::RVInstruction* next, backend::riscv::RVInstruction* far_next) {
    // TODO: 匹配eq模式
    return false;
}

bool CalculateOpt::match_ne(backend::riscv::RVInstruction* now, backend::riscv::RVInstruction* next, backend::riscv::RVInstruction* far_next) {
    // TODO: 匹配ne模式
    return false;
}

bool CalculateOpt::match_sge_and_sle(backend::riscv::RVInstruction* now, backend::riscv::RVInstruction* next, backend::riscv::RVInstruction* far_next) {
    // TODO: 匹配sge和sle模式
    return false;
}

bool CalculateOpt::match_slt_and_sgt(backend::riscv::RVInstruction* now, backend::riscv::RVInstruction* next) {
    // TODO: 匹配slt和sgt模式
    return false;
}

bool CalculateOpt::match_far_next(backend::riscv::RVInstruction* now, backend::riscv::RVInstruction* next, backend::riscv::RVInstruction* far_next) {
    // TODO: 匹配far_next模式
    return false;
}

void CalculateOpt::icmp_branch_to_branch(backend::riscv::RVBasicBlock* block) {
    // TODO: 将icmp和branch合并
}

void CalculateOpt::pre_ra_const_value_reuse(backend::riscv::RVBasicBlock* block) {
    // TODO: 寄存器分配前常量值重用
}

void CalculateOpt::li_to_lui(backend::riscv::RVBasicBlock* block) {
    // TODO: li转换为lui
}

void CalculateOpt::pre_ra_const_imm_cal_reuse(backend::riscv::RVBasicBlock* block) {
    // TODO: 寄存器分配前常量立即数计算重用
}

void CalculateOpt::pre_ra_const_pointer_reuse(backend::riscv::RVBasicBlock* block) {
    // TODO: 寄存器分配前常量指针重用
}

void CalculateOpt::aft_bin_const_value_reuse(backend::riscv::RVBasicBlock* block) {
    // TODO: 块内联后常量值重用
}

void CalculateOpt::remove_same_mv(backend::riscv::RVBasicBlock* block) {
    // TODO: 删除相同的mv
}

void CalculateOpt::sub_zero_remove(backend::riscv::RVBasicBlock* block) {
    // TODO: 删除减零操作
}

bool CalculateOpt::ls_conflict(backend::riscv::RVBasicBlock* block, int i, int j, bool check_in_lw, backend::riscv::RVReg* base, long offset) {
    // TODO: 检查load/store冲突
    return false;
}

void CalculateOpt::lsw_to_lsd(backend::riscv::RVBasicBlock* block) {
    // TODO: lsw转换为lsd
}

void CalculateOpt::mv_copy(backend::riscv::RVReg* bef, backend::riscv::RVReg* aft) {
    // TODO: 复制mv
}

backend::riscv::RVReg* CalculateOpt::li_find(backend::riscv::RVReg* best_reg, long value) {
    // TODO: 查找li
    return nullptr;
}

} // namespace backend::opt 