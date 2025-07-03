#include "rv_reg_allocator.hpp"
#include "rv_function.hpp"
#include "rv_basic_block.hpp"
#include "rv_instruction.hpp"
#include <unordered_set>
#include <unordered_map>
#include <stack>
#include <vector>
#include <algorithm>
#include <cassert>

namespace backend::riscv {

void RVRegAllocator::allocate(RVModule& module) {
    // 遍历所有函数，逐个分配寄存器
    for (const auto& func : module.get_functions()) {
        if (!func->get_blocks().empty()) {
            allocate_function(func);
        }
    }
}

void RVRegAllocator::allocate_function(const std::shared_ptr<RVFunction>& func) {
    // 1. 活跃信息分析
    func->liveness_analysis();
    // 2. 构建冲突图
    build_interference_graph(func);
    // 3. 分类工作表
    make_worklists(func);
    // 4. 主循环
    main_loop(func);
    // 5. 着色
    assign_colors(func);
    // 6. 溢出重写（如有）
    rewrite_program(func);
}

} // namespace backend::riscv
