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

    ~RVRegAllocator();

    // 关键数据结构
    using OperandSet = std::unordered_set<RVOperand*>;
    using OperandMap = std::unordered_map<RVOperand*, OperandSet>;
    using RegSet = std::unordered_set<RVRegister*>;
    using RegMap = std::unordered_map<RVRegister*, RegSet>;

private:
    // 单个函数的分配主流程
    void allocate_function(RVFunction *func);

    // 初始化函数
    void initialize(RVFunction *func);

    // 生成保护移动指令
    void gen_protection_move(
        std::vector<RVInstruction*> &head_insts,
        std::vector<RVInstruction*>::iterator head_insert,
        const std::vector<std::pair<std::vector<RVInstruction*>*, std::vector<RVInstruction*>::iterator>> &tail_nodes,
        RVFunction *func) const;

    // 图构建和工作表初始化
    void add_edge(RVOperand *u, RVOperand *v);
    void build_graph(RVFunction *func);
    void make_worklist(RVFunction *func);

    // 主循环
    void main_loop(RVFunction *func);

    // 主循环核心操作
    void simplify();
    void coalesce();
    void freeze();
    void select_spill();

    // 着色
    void assign_color();

    // 溢出重写
    void rewrite_program(RVFunction *func);

    // 辅助函数声明
    void decrement_degree(RVOperand *m);
    bool move_related(RVOperand *n);
    std::unordered_set<RVInstruction*> node_moves(RVOperand *n);
    OperandSet adjacent(RVOperand *n);

    // 新增辅助函数声明
    RVOperand* get_alias(RVOperand *n);
    void add_worklist(RVOperand *u);
    bool OK(RVOperand *t, RVOperand *r);
    bool conservative(const OperandSet &nodes);
    void combine(RVOperand *u, RVOperand *v);
    void freeze_moves(RVRegister *u);
    static double get_prio_for_spill(RVRegister *r);
    std::unordered_set<int> init_ok_colors() const;
    void enable_moves(const OperandSet &nodes);
    std::vector<RVRegister*> get_call_defs() const;

    // 指令插入辅助函数
    static void insert_instruction_before(const RVInstruction *target,
                                   RVInstruction *new_inst);
    static void insert_instruction_after(RVInstruction *target,
                                  RVInstruction *new_inst);

    OperandSet simplify_worklist, freeze_worklist, spill_worklist;
    OperandSet spilled_nodes, coalesced_nodes, colored_nodes;
    std::stack<RVOperand*> select_stack;

    std::unordered_set<RVInstruction*> coalesced_moves, constrained_moves, frozen_moves, worklist_moves,
        active_moves;

    struct PairHash {
        template <typename T1, typename T2>
        std::size_t operator()(const std::pair<T1, T2> &p) const {
            return std::hash<T1>()(p.first) ^ (std::hash<T2>()(p.second) << 1);
        }
    };
    std::unordered_set<std::pair<RVOperand*, RVOperand*>, PairHash> adj_set;
    OperandMap adj_list;
    std::unordered_map<RVOperand*, int> degree;
    std::unordered_map<RVOperand*, int> color;

    // 当前处理的寄存器类型
    RVRegister::RegType current_type;

    // 常量定义
    static constexpr int K = 27;  // 可用寄存器数量（跳过zero,ra,sp,gp,tp）

    // 修正 move_list 类型定义
    std::unordered_map<RVOperand*, std::unordered_set<RVInstruction*>> move_list;

    // 别名映射
    std::unordered_map<RVOperand*, RVOperand*> alias;

    // 活跃信息映射
    std::unordered_map<RVBasicBlock*, LiveInfo*> live_info_map;
    // ... 其它辅助成员 ...
};

}  // namespace backend::riscv

#endif
