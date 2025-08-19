#pragma once

#include <unordered_set>
#include <vector>

#include "backend/riscv/rv_basic_block.hpp"
#include "backend/riscv/rv_function.hpp"
#include "ir/support.hpp"

namespace backend::opt::back_loop {

class RiscLoop {
public:
    std::unordered_set<backend::riscv::RVBasicBlock *> blocks;
    std::unordered_set<backend::riscv::RVBasicBlock *> enterings;
    std::unordered_set<RiscLoop *> sub_loops;

    static void build_loops(backend::riscv::RVFunction *rf,
                            ir::Function *mf,
                            std::unordered_map<ir::BasicBlock *, backend::riscv::RVBasicBlock *> &map);

private:
    static RiscLoop *rec_build_loop(std::shared_ptr<ir::opt_support::LoopInfo> loop,
                                    std::unordered_map<ir::BasicBlock *, backend::riscv::RVBasicBlock *> &map);
};

}  // namespace backend::opt::back_loop
