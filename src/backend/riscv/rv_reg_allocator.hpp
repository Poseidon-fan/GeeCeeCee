#ifndef GEECEECEE_RV_REG_ALLOCATOR_HPP
#define GEECEECEE_RV_REG_ALLOCATOR_HPP

#include <memory>
#include "rv_module.hpp"
#include <unordered_set>
#include <unordered_map>
#include <stack>
#include <vector>
#include <list>
#include <algorithm>
#include <cassert>

namespace backend::riscv {

class RVRegAllocator {
public:
    // 主入口：对整个模块分配寄存器
    void allocate(RVModule& module);
private:
    // 单个函数的分配主流程
    void allocate_function(const std::shared_ptr<RVFunction>& func);
    // 冲突图构建
    void build_interference_graph(const std::shared_ptr<RVFunction>& func);
    // 分类工作表
    void make_worklists(const std::shared_ptr<RVFunction>& func);
    // 主循环
    void main_loop(const std::shared_ptr<RVFunction>& func);
    // 着色
    void assign_colors(const std::shared_ptr<RVFunction>& func);
    // 溢出重写
    void rewrite_program(const std::shared_ptr<RVFunction>& func);
    // ... 其它辅助方法和数据结构 ...
};

} // namespace backend::riscv

#endif
