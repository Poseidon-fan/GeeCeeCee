#pragma once

#include <list>
#include <unordered_set>
#include <vector>

#include "backend/opt/back_loop/risc_loop.hpp"
#include "backend/opt/gp_pooling/gp_pool.hpp"
#include "backend/opt/memory_opt/unknown_base_ls_opt.hpp"
#include "backend/riscv/rv_basic_block.hpp"
#include "backend/riscv/rv_function.hpp"
#include "backend/riscv/rv_instruction.hpp"
#include "backend/riscv/rv_module.hpp"
#include "backend/riscv/rv_operand.hpp"

namespace backend::opt::back_loop {

class LoopConstLift {
public:
    static void run(backend::riscv::RVModule *module);

private:
    static void run_on_func(backend::riscv::RVFunction *function);
    static bool check_on_loop(backend::riscv::RVFunction *function, RiscLoop *loop);
    static void run_on_loop(RiscLoop *loop);
    static void run_on_block_bef_ra(backend::riscv::RVBasicBlock *block);

    static int temp_cnt;
    static constexpr bool LIFT_FLW_POOL = false;
};

}  // namespace backend::opt::back_loop
