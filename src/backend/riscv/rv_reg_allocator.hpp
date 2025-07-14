#ifndef GEECEECEE_RV_REG_ALLOCATOR_HPP
#define GEECEECEE_RV_REG_ALLOCATOR_HPP

#include <algorithm>
#include <cassert>
#include <functional>
#include <list>
#include <memory>
#include <stack>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "live_info.hpp"
#include "rv_module.hpp"
#include "rv_reg_info.hpp"
#include "rv_basic_block.hpp"

namespace backend::riscv {

class RVRegAllocator {
public:
    // 主入口：对整个模块分配寄存器
    void allocate(RVModule &module);
    void simple_allocate(RVModule &module);

    // 关键数据结构
    using OperandSet = std::unordered_set<std::shared_ptr<RVOperand>>;
    using OperandMap = std::unordered_map<std::shared_ptr<RVOperand>, OperandSet>;
    using RegSet = std::unordered_set<std::shared_ptr<RVRegister>>;
    using RegMap = std::unordered_map<std::shared_ptr<RVRegister>, RegSet>;

private:
    // 单个函数的分配主流程
    void allocate_function(const std::shared_ptr<RVFunction> &func);

    // 初始化函数
    void initialize(const std::shared_ptr<RVFunction> &func);

    // 生成保护移动指令
    void gen_protection_move(
        std::vector<std::shared_ptr<RVInstruction>> &head_insts,
        std::vector<std::shared_ptr<RVInstruction>>::iterator head_insert,
        const std::vector<std::pair<std::vector<std::shared_ptr<RVInstruction>>*, std::vector<std::shared_ptr<RVInstruction>>::iterator>> &tail_nodes,
        const std::shared_ptr<RVFunction> &func) const;

    // 替换虚拟寄存器为物理寄存器
    void replace_virtual_registers(const std::shared_ptr<RVFunction> &func);

    // 图构建和工作表初始化
    void add_edge(const std::shared_ptr<RVRegister> &u, const std::shared_ptr<RVRegister> &v);
    void build_graph(const std::shared_ptr<RVFunction> &func);
    void make_worklist(const std::shared_ptr<RVFunction> &func);

    // 主循环
    void main_loop(const std::shared_ptr<RVFunction> &func);

    // 主循环核心操作
    void simplify();
    void coalesce();
    void freeze();
    void select_spill();

    // 着色
    void assign_color();

    // 溢出重写
    void rewrite_program(const std::shared_ptr<RVFunction> &func);

    // 辅助函数声明
    void decrement_degree(const std::shared_ptr<RVOperand> &m);
    bool move_related(const std::shared_ptr<RVOperand> &n);
    std::unordered_set<std::shared_ptr<RVInstruction>> node_moves(const std::shared_ptr<RVOperand> &n);
    OperandSet adjacent(const std::shared_ptr<RVOperand> &n);

    // 新增辅助函数声明
    std::shared_ptr<RVRegister> get_alias(const std::shared_ptr<RVRegister> &n);
    void add_worklist(const std::shared_ptr<RVRegister> &u);
    bool OK(const std::shared_ptr<RVRegister> &t, const std::shared_ptr<RVRegister> &r);
    bool conservative(const OperandSet &nodes);
    void combine(const std::shared_ptr<RVRegister> &u, const std::shared_ptr<RVRegister> &v);
    void freeze_moves(const std::shared_ptr<RVRegister> &u);
    double get_prio_for_spill(const std::shared_ptr<RVRegister> &r);
    std::unordered_set<int> init_ok_colors() const;
    void enable_moves(const OperandSet &nodes);
    std::vector<std::shared_ptr<RVRegister>> get_call_defs() const;

    // 指令插入辅助函数
    void insert_instruction_before(const std::shared_ptr<RVInstruction> &target,
                                   const std::shared_ptr<RVInstruction> &new_inst);
    void insert_instruction_after(const std::shared_ptr<RVInstruction> &target,
                                  const std::shared_ptr<RVInstruction> &new_inst);

    OperandSet simplify_worklist, freeze_worklist, spill_worklist;
    OperandSet spilled_nodes, coalesced_nodes, colored_nodes;
    std::stack<std::shared_ptr<RVOperand>> select_stack;

    std::unordered_set<std::shared_ptr<RVInstruction>> coalesced_moves, constrained_moves, frozen_moves, worklist_moves,
        active_moves;

    struct PairHash {
        template <typename T1, typename T2>
        std::size_t operator()(const std::pair<T1, T2> &p) const {
            return std::hash<T1>()(p.first) ^ (std::hash<T2>()(p.second) << 1);
        }
    };
    std::unordered_set<std::pair<std::shared_ptr<RVRegister>, std::shared_ptr<RVRegister>>, PairHash> adj_set;
    OperandMap adj_list;
    std::unordered_map<std::shared_ptr<RVOperand>, int> degree;
    std::unordered_map<std::shared_ptr<RVRegister>, int> color;

    // 当前处理的寄存器类型
    RVRegister::Type current_type;

    // 常量定义
    static constexpr int K = 27;  // 可用寄存器数量（跳过zero,ra,sp,gp,tp）

    // 修正 move_list 类型定义
    std::unordered_map<std::shared_ptr<RVOperand>, std::unordered_set<std::shared_ptr<RVInstruction>>> move_list;

    // 别名映射
    std::unordered_map<std::shared_ptr<RVOperand>, std::shared_ptr<RVOperand>> alias;

    // 活跃信息映射
    std::unordered_map<std::shared_ptr<RVBasicBlock>, std::shared_ptr<LiveInfo>> live_info_map;
    // ... 其它辅助成员 ...
};

}  // namespace backend::riscv

#endif
