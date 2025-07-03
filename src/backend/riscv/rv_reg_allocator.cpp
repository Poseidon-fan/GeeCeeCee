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
    for (const auto& kv : module.get_functions()) {
        const auto& func = kv.second;
        if (!func->get_blocks().empty()) {
            allocate_function(func);
        }
    }
}

void RVRegAllocator::allocate_function(const std::shared_ptr<RVFunction>& func) {
    // 1. 活跃信息分析
    func->liveness_analysis();
    // 2. 构建冲突图
    build_graph(func);
    // 3. 分类工作表
    make_worklist(func);
    // 4. 主循环
    main_loop(func);
    // 5. 着色
    assign_color();
    // 6. 溢出重写（如有）
    rewrite_program(func);
}

void RVRegAllocator::build_graph(const std::shared_ptr<RVFunction>& func) {
    // 清空冲突图相关结构
    adj_set.clear();
    adj_list.clear();
    degree.clear();
    move_list.clear();
    worklist_moves.clear();
    
    // 遍历所有基本块
    for (const auto& block : func->get_blocks()) {
        // 获取该块的 live_out
        const auto& live_out = block->get_live_info().live_out;
        // 逆序遍历指令
        std::unordered_set<std::shared_ptr<RVRegister>> live = live_out;
        const auto& insts = block->get_insts();
        for (auto it = insts.rbegin(); it != insts.rend(); ++it) {
            const auto& inst = *it;
            auto def = inst->get_def();
            auto uses = inst->get_uses();
            if (def) {
                for (const auto& reg : live) {
                    if (reg != def) {
                        // 添加冲突边
                        add_edge(def, reg);
                    }
                }
                live.erase(def);
            }
            for (const auto& reg : uses) {
                live.insert(reg);
            }
            
            // 处理move指令
            if (auto move_inst = std::dynamic_pointer_cast<RVMv>(inst)) {
                auto src = std::dynamic_pointer_cast<RVRegister>(move_inst->get_operands()[0]);
                auto dst = move_inst->get_def();
                
                if (move_list.find(src) == move_list.end()) {
                    move_list[src] = std::unordered_set<std::shared_ptr<RVInstruction>>();
                }
                if (move_list.find(dst) == move_list.end()) {
                    move_list[dst] = std::unordered_set<std::shared_ptr<RVInstruction>>();
                }
                
                move_list[src].insert(move_inst);
                move_list[dst].insert(move_inst);
                worklist_moves.insert(move_inst);
            }
        }
    }
}

void RVRegAllocator::make_worklist(const std::shared_ptr<RVFunction>& func) {
    simplify_worklist.clear();
    freeze_worklist.clear();
    spill_worklist.clear();
    spilled_nodes.clear();
    coalesced_nodes.clear();
    colored_nodes.clear();
    
    // 遍历所有虚拟寄存器
    for (const auto& block : func->get_blocks()) {
        for (const auto& inst : block->get_insts()) {
            auto def = inst->get_def();
            if (def && !def->is_precolored()) {
                if (degree[def] >= K) {
                    spill_worklist.insert(def);
                } else if (move_related(def)) {
                    freeze_worklist.insert(def);
                } else {
                    simplify_worklist.insert(def);
                }
            }
            
            for (const auto& use : inst->get_operands()) {
                if (!use->is_precolored()) {
                    if (degree[use] >= K) {
                        spill_worklist.insert(use);
                    } else if (move_related(use)) {
                        freeze_worklist.insert(use);
                    } else {
                        simplify_worklist.insert(use);
                    }
                }
            }
        }
    }
}

void RVRegAllocator::main_loop(const std::shared_ptr<RVFunction>& func) {
    // 对标 Java RegAllocator 主循环
    while (!simplify_worklist.empty() || !worklist_moves.empty() ||
           !freeze_worklist.empty() || !spill_worklist.empty()) {
        if (!simplify_worklist.empty()) {
            simplify();
        } else if (!worklist_moves.empty()) {
            coalesce();
        } else if (!freeze_worklist.empty()) {
            freeze();
        } else if (!spill_worklist.empty()) {
            select_spill();
        }
    }
}

void RVRegAllocator::simplify() {
    // 弹出一个节点，压入 select_stack
    auto n = *simplify_worklist.begin();
    simplify_worklist.erase(n);
    select_stack.push(n);
    // 对所有邻接节点调用 decrement_degree
    for (const auto& m : adj_list[n]) {
        decrement_degree(m);
    }
}

void RVRegAllocator::coalesce() {
    auto m = *worklist_moves.begin();
    worklist_moves.erase(m);
    
    auto x = get_alias(m->get_def());
    auto y = get_alias(std::dynamic_pointer_cast<RVRegister>(m->get_operands()[0]));
    
    std::shared_ptr<RVRegister> u, v;
    if (y->is_precolored()) {
        u = y;
        v = x;
    } else {
        u = x;
        v = y;
    }
    
    if (u == v) {
        coalesced_moves.insert(m);
        add_worklist(u);
    } else if (v->is_precolored() || adj_set.find({u, v}) != adj_set.end()) {
        constrained_moves.insert(m);
        add_worklist(u);
        add_worklist(v);
    } else {
        bool flag = true;
        if (u->is_precolored()) {
            for (const auto& t : adjacent(v)) {
                flag = flag && OK(std::dynamic_pointer_cast<RVRegister>(t), u);
            }
        } else {
            OperandSet computed_nodes;
            auto adj_u = adjacent(u);
            auto adj_v = adjacent(v);
            computed_nodes.insert(adj_u.begin(), adj_u.end());
            computed_nodes.insert(adj_v.begin(), adj_v.end());
            flag = conservative(computed_nodes);
        }
        
        if (flag) {
            coalesced_moves.insert(m);
            combine(u, v);
            add_worklist(u);
        } else {
            active_moves.insert(m);
        }
    }
}

void RVRegAllocator::freeze() {
    auto u = *freeze_worklist.begin();
    freeze_worklist.erase(u);
    simplify_worklist.insert(u);
    freeze_moves(std::dynamic_pointer_cast<RVRegister>(u));
}

void RVRegAllocator::select_spill() {
    std::shared_ptr<RVRegister> m = nullptr;
    bool first = true;
    
    for (const auto& wait_spill : spill_worklist) {
        auto v_cmp = std::dynamic_pointer_cast<RVRegister>(wait_spill);
        if (first) {
            m = v_cmp;
            first = false;
        } else if (get_prio_for_spill(v_cmp) < get_prio_for_spill(m)) {
            m = v_cmp;
        }
    }
    
    spill_worklist.erase(m);
    simplify_worklist.insert(m);
    freeze_moves(m);
}

void RVRegAllocator::assign_color() {
    while (!select_stack.empty()) {
        auto n = select_stack.top();
        select_stack.pop();
        
        auto ok_colors = init_ok_colors();
        
        if (adj_list.find(n) == adj_list.end()) {
            adj_list[n] = OperandSet();
        }
        
        for (const auto& w : adj_list[n]) {
            auto alias_w = get_alias(std::dynamic_pointer_cast<RVRegister>(w));
            if (alias_w->is_precolored() || colored_nodes.find(alias_w) != colored_nodes.end()) {
                ok_colors.erase(color[alias_w]);
            }
        }
        
        if (ok_colors.empty()) {
            spilled_nodes.insert(n);
        } else {
            colored_nodes.insert(std::dynamic_pointer_cast<RVRegister>(n));
            auto c = *ok_colors.begin();
            color[std::dynamic_pointer_cast<RVRegister>(n)] = c;
        }
    }
    
    for (const auto& n : coalesced_nodes) {
        auto reg_n = std::dynamic_pointer_cast<RVRegister>(n);
        color[reg_n] = color[get_alias(reg_n)];
    }
}

void RVRegAllocator::rewrite_program(const std::shared_ptr<RVFunction>& func) {
    if (spilled_nodes.empty()) return;
    
    // 为每个溢出虚拟寄存器分配栈空间
    std::unordered_map<std::shared_ptr<RVRegister>, int> spill_offsets;
    int stack_offset = func->get_stack_size();
    for (const auto& reg : spilled_nodes) {
        spill_offsets[std::dynamic_pointer_cast<RVRegister>(reg)] = stack_offset;
        stack_offset += 4; // 假设每个溢出寄存器4字节
    }
    
    // 遍历所有基本块和指令，插入 load/store
    for (const auto& block : func->get_blocks()) {
        auto& insts = const_cast<std::vector<std::shared_ptr<RVInstruction>>&>(block->get_insts());
        for (size_t i = 0; i < insts.size(); ++i) {
            auto& inst = insts[i];
            auto def = inst->get_def();
            auto uses = inst->get_uses();
            
            // 对 uses 中溢出寄存器，插入 load
            for (const auto& reg : uses) {
                if (spilled_nodes.count(reg)) {
                    // 插入 lw reg, offset(sp)
                    auto load_inst = RVLw::create(reg, RVImmediate::create(spill_offsets[reg]), reg_info::get_sp());
                    insts.insert(insts.begin() + i, load_inst);
                    ++i;
                }
            }
            
            // 对 def 是溢出寄存器，插入 store
            if (def && spilled_nodes.count(def)) {
                // 插入 sw reg, offset(sp)
                auto store_inst = RVSw::create(def, RVImmediate::create(spill_offsets[def]), reg_info::get_sp());
                insts.insert(insts.begin() + i + 1, store_inst);
                ++i;
            }
        }
    }
    
    // 更新函数栈空间
    func->set_stack_size(stack_offset);
}

void RVRegAllocator::decrement_degree(const std::shared_ptr<RVOperand>& m) {
    degree[m]--;
    if (degree[m] == K - 1) {
        spill_worklist.erase(m);
        if (move_related(m)) {
            freeze_worklist.insert(m);
        } else {
            simplify_worklist.insert(m);
        }
    }
}

bool RVRegAllocator::move_related(const std::shared_ptr<RVOperand>& n) {
    return !node_moves(n).empty();
}

std::unordered_set<std::shared_ptr<RVInstruction>> RVRegAllocator::node_moves(const std::shared_ptr<RVOperand>& n) {
    std::unordered_set<std::shared_ptr<RVInstruction>> result;
    if (move_list.find(n) != move_list.end()) {
        result = move_list[n];
    }
    
    std::unordered_set<std::shared_ptr<RVInstruction>> tmp_set = active_moves;
    tmp_set.insert(worklist_moves.begin(), worklist_moves.end());
    
    std::unordered_set<std::shared_ptr<RVInstruction>> intersection;
    for (const auto& m : result) {
        if (tmp_set.find(m) != tmp_set.end()) {
            intersection.insert(m);
        }
    }
    return intersection;
}

RVRegAllocator::OperandSet RVRegAllocator::adjacent(const std::shared_ptr<RVOperand>& n) {
    OperandSet result;
    if (adj_list.find(n) != adj_list.end()) {
        result = adj_list[n];
    }
    
    // select_stack 不能直接范围for，需拷贝遍历
    std::stack<std::shared_ptr<RVOperand>> tmp_stack = select_stack;
    while (!tmp_stack.empty()) {
        result.erase(tmp_stack.top());
        tmp_stack.pop();
    }
    
    for (const auto& x : coalesced_nodes) {
        result.erase(x);
    }
    return result;
}

std::shared_ptr<RVRegister> RVRegAllocator::get_alias(const std::shared_ptr<RVRegister>& n) {
    if (coalesced_nodes.find(n) != coalesced_nodes.end()) {
        return get_alias(std::dynamic_pointer_cast<RVRegister>(alias[n]));
    } else {
        return n;
    }
}

void RVRegAllocator::add_worklist(const std::shared_ptr<RVRegister>& u) {
    if (!u->is_precolored() && !move_related(u) && (degree.find(u) != degree.end() && degree[u] < K)) {
        freeze_worklist.erase(u);
        simplify_worklist.insert(u);
    }
}

bool RVRegAllocator::OK(const std::shared_ptr<RVRegister>& t, const std::shared_ptr<RVRegister>& r) {
    return (degree.find(t) != degree.end() && degree[t] < K) || t->is_precolored() || adj_set.find({t, r}) != adj_set.end();
}

bool RVRegAllocator::conservative(const OperandSet& nodes) {
    int k = 0;
    for (const auto& n : nodes) {
        if (degree.find(n) != degree.end() && degree[n] >= K) {
            k++;
        }
        if (k == K) {
            return false;
        }
    }
    return true;
}

void RVRegAllocator::combine(const std::shared_ptr<RVRegister>& u, const std::shared_ptr<RVRegister>& v) {
    if (freeze_worklist.find(v) != freeze_worklist.end()) {
        freeze_worklist.erase(v);
    } else {
        spill_worklist.erase(v);
    }
    
    coalesced_nodes.insert(v);
    alias[v] = u;
    
    if (move_list.find(u) != move_list.end() && move_list.find(v) != move_list.end()) {
        move_list[u].insert(move_list[v].begin(), move_list[v].end());
    }
    
    OperandSet v_nodes = {v};
    enable_moves(v_nodes);
    
    for (const auto& t : adj_list[v]) {
        add_edge(std::dynamic_pointer_cast<RVRegister>(t), u);
        decrement_degree(t);
    }
    
    if (degree.find(u) != degree.end() && degree[u] >= K && freeze_worklist.find(u) != freeze_worklist.end()) {
        freeze_worklist.erase(u);
        spill_worklist.insert(u);
    }
}

void RVRegAllocator::freeze_moves(const std::shared_ptr<RVRegister>& u) {
    auto moves = node_moves(u);
    for (const auto& m : moves) {
        auto x = m->get_def();
        auto y = std::dynamic_pointer_cast<RVRegister>(m->get_operands()[0]);
        std::shared_ptr<RVRegister> v;
        
        if (get_alias(y) == get_alias(u)) {
            v = get_alias(x);
        } else {
            v = get_alias(y);
        }
        
        active_moves.erase(m);
        frozen_moves.insert(m);
        
        if (node_moves(v).empty() && (degree.find(v) != degree.end() && degree[v] < K)) {
            freeze_worklist.erase(v);
            simplify_worklist.insert(v);
        }
    }
}

double RVRegAllocator::get_prio_for_spill(const std::shared_ptr<RVRegister>& r) {
    // TODO: 实现更复杂的启发式算法，考虑循环因子等
    return 1.0; // 简单实现，后续可优化
}

std::unordered_set<int> RVRegAllocator::init_ok_colors() {
    std::unordered_set<int> ok_colors;
    if (current_type == RVRegister::Type::INT) {
        // 整数寄存器: 5-31 (跳过zero,ra,sp,gp,tp)
        for (int i = 5; i <= 31; i++) {
            ok_colors.insert(i);
        }
    } else {
        // 浮点寄存器: 0-31
        for (int i = 0; i <= 31; i++) {
            ok_colors.insert(i);
        }
    }
    return ok_colors;
}

void RVRegAllocator::enable_moves(const OperandSet& nodes) {
    for (const auto& n : nodes) {
        auto moves = node_moves(n);
        for (const auto& m : moves) {
            if (active_moves.find(m) != active_moves.end()) {
                active_moves.erase(m);
                worklist_moves.insert(m);
            }
        }
    }
}

void RVRegAllocator::add_edge(const std::shared_ptr<RVRegister>& u, const std::shared_ptr<RVRegister>& v) {
    // 确保u v是同一类型的寄存器（float或者int）
    bool u_is_int_type = (u->get_type() == RVRegister::Type::INT);
    bool v_is_int_type = (v->get_type() == RVRegister::Type::INT);
    bool is_same_type = u_is_int_type == v_is_int_type;
    bool current_is_int_type = (current_type == RVRegister::Type::INT);
    
    if (is_same_type && adj_set.find({u, v}) == adj_set.end() && u != v) {
        if (!((u_is_int_type && current_type == RVRegister::Type::INT) ||
              (!u_is_int_type && current_type == RVRegister::Type::FLOAT))) {
            return;
        }
        
        adj_set.insert({u, v});
        adj_set.insert({v, u});
        
        if (!u->is_precolored()) {
            if (adj_list.find(u) == adj_list.end()) {
                adj_list[u] = OperandSet();
            }
            adj_list[u].insert(v);
            if (degree.find(u) == degree.end()) {
                degree[u] = 1;
            } else {
                degree[u]++;
            }
        }
        
        if (!v->is_precolored()) {
            if (adj_list.find(v) == adj_list.end()) {
                adj_list[v] = OperandSet();
            }
            adj_list[v].insert(u);
            if (degree.find(v) == degree.end()) {
                degree[v] = 1;
            } else {
                degree[v]++;
            }
        }
    }
}

} // namespace backend::riscv


