#include "backend/opt/back_loop/risc_loop.hpp"

namespace backend::opt::back_loop {

void RiscLoop::build_loops(backend::riscv::RVFunction *rf,
                           ir::Function *mf,
                           std::unordered_map<ir::BasicBlock *, backend::riscv::RVBasicBlock *> &map) {
    // 获取中端函数的循环信息
    auto &loop_forest = mf->opt_info.loop_forest;
    if (loop_forest.empty()) return;

    // 为每个顶层循环构建RiscLoop，使用LoopForest的迭代器
    for (auto loop : loop_forest) {
        rf->add_loop(rec_build_loop(loop, map));
    }
}

RiscLoop *RiscLoop::rec_build_loop(std::shared_ptr<ir::opt_support::LoopInfo> loop,
                                   std::unordered_map<ir::BasicBlock *, backend::riscv::RVBasicBlock *> &map) {
    auto *risc_loop = new RiscLoop();

    // 添加进入块（enterings）
    for (const auto &entering : loop->enterings) {
        auto it = map.find(entering.get());
        if (it != map.end()) {
            risc_loop->enterings.insert(it->second);
        } else {
            assert(false);
        }
    }

    // 添加循环中的所有基本块
    for (auto &block : loop->blocks) {
        auto it = map.find(block.get());
        if (it != map.end()) {
            risc_loop->blocks.insert(it->second);
        } else {
            assert(false);
        }
    }

    // 递归构建子循环
    for (auto &sub_loop : loop->children) {
        risc_loop->sub_loops.insert(rec_build_loop(sub_loop, map));
    }

    return risc_loop;
}

}  // namespace backend::opt::back_loop
