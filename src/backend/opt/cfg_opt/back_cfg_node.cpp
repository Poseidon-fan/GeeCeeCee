#include "backend/opt/cfg_opt/back_cfg_node.hpp"

namespace backend::opt::cfg_opt {

void BackCFGNode::connect(std::unordered_map<backend::riscv::RVBasicBlock *, BackCFGNode *> &result,
                          backend::riscv::RVBasicBlock *src,
                          backend::riscv::RVBasicBlock *dst,
                          double prob) {
    // TODO: 连接CFG节点
}

}  // namespace backend::opt::cfg_opt
