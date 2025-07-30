#include "backend/opt/cfg_opt/gen_cfg.hpp"

namespace backend::opt::cfg_opt {

std::unordered_map<backend::riscv::RVBasicBlock*, BackCFGNode*> GenCFG::calc_cfg(backend::riscv::RVFunction* func) {
    // TODO: 计算CFG
    return std::unordered_map<backend::riscv::RVBasicBlock*, BackCFGNode*>();
}

void GenCFG::debug(const std::unordered_map<backend::riscv::RVBasicBlock*, BackCFGNode*>& cfg) {
    // TODO: 调试CFG
}

std::unordered_map<backend::riscv::RVBasicBlock*, double> GenCFG::call_freq(backend::riscv::RVFunction* func, 
                                                              std::unordered_map<backend::riscv::RVBasicBlock*, BackCFGNode*>& cfg) {
    // TODO: 计算调用频率
    return std::unordered_map<backend::riscv::RVBasicBlock*, double>();
}

std::vector<double> GenCFG::solve(int n, double* mat) {
    // TODO: 解决线性方程组
    return std::vector<double>();
}

} // namespace backend::opt::cfg_opt 