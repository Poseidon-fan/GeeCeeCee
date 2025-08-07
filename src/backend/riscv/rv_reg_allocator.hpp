#ifndef GEECEECEE_RV_REG_ALLOCATOR_HPP
#define GEECEECEE_RV_REG_ALLOCATOR_HPP

#include <list>
#include <stack>
#include <vector>

#include "rv_basic_block.hpp"
#include "rv_module.hpp"

namespace backend::riscv {

class RVRegAllocator {
public:
    // 主入口：对整个模块分配寄存器
    void allocate(RVModule &module);
    ~RVRegAllocator();

    // 关键数据结构
    using OperandSet = std::unordered_set<RVReg *>;
    using OperandMap = std::unordered_map<RVReg *, OperandSet>;

private:
    // 单个函数的分配主流程
    void allocate_function(RVFunction *func);

    // 初始化函数
    void initialize(RVFunction *func);

    // 生成保护移动指令
    void gen_protection_move(RVInstruction *head_inst,
                             const std::vector<RVInstruction *> &tail_nodes,
                             RVFunction *func);

    // 图构建和工作表初始化
    void add_edge(RVReg *u, RVReg *v);
    void build_graph(RVFunction *func);
    void make_worklist(const RVFunction *func);

    // 主循环
    void main_loop();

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
    void decrement_degree(RVReg *m);
    bool move_related(RVReg *n);
    std::unordered_set<RVInstruction *> node_moves(RVReg *n);
    OperandSet adjacent(RVReg *n);

    // 新增辅助函数声明
    RVReg *get_alias(RVReg *n);
    void add_worklist(RVReg *u);
    bool ok(RVReg *t, RVReg *r);
    bool conservative(const OperandSet &nodes);
    void combine(RVReg *u, RVReg *v);
    void freeze_moves(RVReg *u);
    double get_prio_for_spill(RVReg *r);
    std::list<int> init_ok_colors() const;
    void enable_moves(const OperandSet &nodes);
    std::vector<RVPhyReg *> get_call_defs() const;

    OperandSet simplify_worklist = OperandSet();
    OperandSet freeze_worklist = OperandSet();
    OperandSet spill_worklist = OperandSet();
    OperandSet spilled_nodes = OperandSet();
    OperandSet coalesced_nodes = OperandSet();
    OperandSet colored_nodes = OperandSet();
    std::stack<RVReg *> select_stack = std::stack<RVReg *>();

    std::unordered_set<RVInstruction *> coalesced_moves = std::unordered_set<RVInstruction *>();
    std::unordered_set<RVInstruction *> constrained_moves = std::unordered_set<RVInstruction *>();
    std::unordered_set<RVInstruction *> frozen_moves = std::unordered_set<RVInstruction *>();
    std::unordered_set<RVInstruction *> worklist_moves = std::unordered_set<RVInstruction *>();
    std::unordered_set<RVInstruction *> active_moves = std::unordered_set<RVInstruction *>();
    std::unordered_set<std::pair<RVReg *, RVReg *>> adj_set = std::unordered_set<std::pair<RVReg *, RVReg *>>();
    OperandMap adj_list = OperandMap();
    std::unordered_map<RVOperand *, int> degree = std::unordered_map<RVOperand *, int>();
    std::unordered_map<RVOperand *, int> color = std::unordered_map<RVOperand *, int>();

    // 当前处理的寄存器类型
    enum class Phase { NONE, FLOAT, INT };
    Phase phase = Phase::NONE;

    // 常量定义
    static constexpr int K = 27;  // 可用寄存器数量（跳过zero,ra,sp,gp,tp）

    // 修正 move_list 类型定义
    std::unordered_map<RVReg *, std::unordered_set<RVInstruction *>> move_list =
        std::unordered_map<RVReg *, std::unordered_set<RVInstruction *>>();

    // 别名映射
    std::unordered_map<RVReg *, RVReg *> alias = std::unordered_map<RVReg *, RVReg *>();

    // 活跃信息映射
    std::unordered_map<RVBasicBlock *, BlockLiveInfo *> live_info_map =
        std::unordered_map<RVBasicBlock *, BlockLiveInfo *>();

    // 当前处理的函数
    RVFunction *current_function = nullptr;
};

}  // namespace backend::riscv

#endif
