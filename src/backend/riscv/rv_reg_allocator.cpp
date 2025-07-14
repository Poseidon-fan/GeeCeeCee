#include "rv_reg_allocator.hpp"

#include <algorithm>
#include <cassert>
#include <stack>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "rv_basic_block.hpp"
#include "rv_function.hpp"
#include "rv_instruction.hpp"
#include "rv_operand.hpp"
#include "log.hpp"

namespace backend::riscv {

// 工具函数：补全 use-def 链
static void update_use_def_chain(const std::shared_ptr<RVInstruction>& inst) {
    for (const auto& use : inst->get_uses()) use->add_use(inst);
    if (auto def = inst->get_def()) def->add_use(inst);
}

std::shared_ptr<RVFunction> current_function;

void RVRegAllocator::allocate(RVModule &module) {
    // 遍历所有函数，逐个分配寄存器
    for (const auto &kv : module.get_functions()) {
        const auto &func = kv.second;
        if (!func->get_blocks().empty()) {
            allocate_function(func);
        }
    }
}

void RVRegAllocator::allocate_function(const std::shared_ptr<RVFunction> &func) {
    current_function = func;
    enum class Phase { NONE, FLOAT, INT };
    Phase phase = Phase::NONE;
    while (true) {
        if (phase == Phase::NONE) {
            current_type = RVRegister::Type::FLOAT;
            phase = Phase::FLOAT;
        } else if (phase == Phase::FLOAT) {
            current_type = RVRegister::Type::INT;
            phase = Phase::INT;
        } else {
            break;
        }

        // ---- 插入保护指令逻辑 ----
        if (func->get_name() != "main") {
            // 获取第一个基本块的指令 vector
            auto first_block = func->get_blocks().front();
            auto &first_insts = const_cast<std::vector<std::shared_ptr<RVInstruction>> &>(first_block->get_insts());
            auto first_insert = first_insts.begin();
            // 收集所有返回块的 RVJr 指令插入点
            std::vector<std::pair<std::vector<std::shared_ptr<RVInstruction>>*, std::vector<std::shared_ptr<RVInstruction>>::iterator>> tail_nodes;
            for (const auto &block : func->get_blocks()) {
                auto &insts = const_cast<std::vector<std::shared_ptr<RVInstruction>> &>(block->get_insts());
                if (!insts.empty()) {
                    // 逆序查找 RVJr
                    for (auto it = insts.rbegin(); it != insts.rend(); ++it) {
                        if (std::dynamic_pointer_cast<RVJr>(*it)) {
                            // 记录插入点（RVJr 之前）
                            tail_nodes.emplace_back(&insts, std::next(it).base());
                            break;
                        }
                    }
                }
            }
            // 生成保护指令
            gen_protection_move(first_insts, first_insert, tail_nodes, func);
        }

        bool has_tail_call = true;
        while (has_tail_call) {
            initialize(func);
            has_tail_call = false;
            build_graph(func);
            make_worklist(func);

            main_loop(func);
            assign_color();

            if (!spilled_nodes.empty()) {
                rewrite_program(func);
                has_tail_call = true;
            }
        }

        // 替换虚拟寄存器为物理寄存器
        // 只对虚拟寄存器分配和替换颜色，物理寄存器直接跳过
        for (const auto &block : func->get_blocks()) {
            auto &insts = const_cast<std::vector<std::shared_ptr<RVInstruction>> &>(block->get_insts());
            for (auto &inst : insts) {
                // 替换定义寄存器
                auto def = inst->get_def();
                auto vir_reg = std::dynamic_pointer_cast<RVVirtualRegister>(def);
                auto def_reg = std::dynamic_pointer_cast<RVRegister>(def);
                if (vir_reg && def_reg && color.find(def_reg) != color.end()) {
                    if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE &&
                        current_type == RVRegister::Type::INT) {
                        auto phy_reg = reg_info::get_cpu_reg(color[def_reg]);
                        inst->replace_def(phy_reg);
                    } else if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE &&
                               current_type == RVRegister::Type::FLOAT) {
                        auto phy_reg = reg_info::get_fpu_reg(color[def_reg]);
                        inst->replace_def(phy_reg);
                    }
                }

                // 替换操作数
                std::unordered_map<std::shared_ptr<RVOperand>, std::shared_ptr<RVOperand>> replace_map;
                for (const auto &operand : inst->get_operands()) {
                    auto vir_op = std::dynamic_pointer_cast<RVVirtualRegister>(operand);
                    auto reg_operand = std::dynamic_pointer_cast<RVRegister>(operand);
                    if (vir_op && reg_operand && color.find(reg_operand) != color.end()) {
                        bool is_current_type = false;
                        if (current_type == RVRegister::Type::INT &&
                            vir_op->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE) {
                            is_current_type = true;
                        } else if (current_type == RVRegister::Type::FLOAT &&
                                   vir_op->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
                            is_current_type = true;
                        }
                        if (is_current_type) {
                            if (vir_op->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE &&
                                current_type == RVRegister::Type::INT) {
                                auto phy_reg = reg_info::get_cpu_reg(color[reg_operand]);
                                replace_map[operand] = phy_reg;
                            } else if (vir_op->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE &&
                                       current_type == RVRegister::Type::FLOAT) {
                                auto phy_reg = reg_info::get_fpu_reg(color[reg_operand]);
                                replace_map[operand] = phy_reg;
                            }
                        }
                    }
                }
                // 执行替换
                for (const auto &kv : replace_map) {
                    inst->replace_operand(kv.first, kv.second);
                }
            }
        }
    }
}

void RVRegAllocator::initialize(const std::shared_ptr<RVFunction> &func) {
    // 先进行活跃信息分析，填充live_info_map
    func->liveness_analysis();
    live_info_map.clear();
    for (const auto &block : func->get_blocks()) {
        auto info = std::make_shared<LiveInfo>();
        // 拷贝BlockLiveInfo到LiveInfo
        const auto &blk_info = block->get_live_info();
        info->live_use.insert(blk_info.live_use.begin(), blk_info.live_use.end());
        info->live_def.insert(blk_info.live_def.begin(), blk_info.live_def.end());
        info->live_in.insert(blk_info.live_in.begin(), blk_info.live_in.end());
        info->live_out.insert(blk_info.live_out.begin(), blk_info.live_out.end());
        live_info_map[block] = info;
    }
    // 清空所有数据结构
    simplify_worklist.clear();
    freeze_worklist.clear();
    spill_worklist.clear();
    spilled_nodes.clear();
    coalesced_nodes.clear();
    colored_nodes.clear();

    while (!select_stack.empty()) {
        select_stack.pop();
    }

    coalesced_moves.clear();
    constrained_moves.clear();
    frozen_moves.clear();
    worklist_moves.clear();
    active_moves.clear();

    adj_set.clear();
    adj_list.clear();
    degree.clear();
    move_list.clear();
    alias.clear();
    color.clear();

    // 初始化预着色寄存器
    auto cpu_regs = reg_info::get_all_cpu_regs();
    auto fpu_regs = reg_info::get_all_fpu_regs();

    for (const auto &reg : cpu_regs) {
        colored_nodes.insert(reg);
        color[reg] = reg->get_phys_id();
        degree[reg] = 0x7fffffff;  // INF
    }

    for (const auto &reg : fpu_regs) {
        colored_nodes.insert(reg);
        color[reg] = reg->get_phys_id();
        degree[reg] = 0x7fffffff;  // INF
    }
}

void RVRegAllocator::gen_protection_move(
    std::vector<std::shared_ptr<RVInstruction>> &head_insts,
    std::vector<std::shared_ptr<RVInstruction>>::iterator head_insert,
    const std::vector<std::pair<std::vector<std::shared_ptr<RVInstruction>>*, std::vector<std::shared_ptr<RVInstruction>>::iterator>> &tail_nodes,
    const std::shared_ptr<RVFunction> &func) {
    // 需要保护的寄存器列表：s0, s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11
    std::vector<int> protected_regs = {8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27};
    for (int index : protected_regs) {
        if (current_type == RVRegister::Type::INT) {
            // 整数寄存器保护
            auto phy_reg = reg_info::get_cpu_reg(index);
            auto vir_reg = RVVirtualRegister::create(func->get_next_vreg_index(), RVVirtualRegister::RegType::INT_TYPE, func);
            // 在函数开头插入 mv phy_reg, vir_reg
            auto mv_in = RVMv::create(phy_reg, vir_reg);
            head_insts.insert(head_insert, mv_in);
            update_use_def_chain(mv_in);
            // 在每个返回块前插入 mv vir_reg, phy_reg
            for (const auto &tail : tail_nodes) {
                auto mv_out = RVMv::create(vir_reg, phy_reg);
                tail.first->insert(tail.second, mv_out);
                update_use_def_chain(mv_out);
            }
        } else {
            // 浮点寄存器保护
            auto phy_reg = reg_info::get_fpu_reg(index);
            auto vir_reg = RVVirtualRegister::create(func->get_next_vreg_index(), RVVirtualRegister::RegType::FLOAT_TYPE, func);
            // 在函数开头插入 fmv phy_reg, vir_reg
            auto fmv_in = RVFmv_s::create(phy_reg, vir_reg);
            head_insts.insert(head_insert, fmv_in);
            update_use_def_chain(fmv_in);
            // 在每个返回块前插入 fmv vir_reg, phy_reg
            for (const auto &tail : tail_nodes) {
                auto fmv_out = RVFmv_s::create(vir_reg, phy_reg);
                tail.first->insert(tail.second, fmv_out);
                update_use_def_chain(fmv_out);
            }
        }
    }
}

void RVRegAllocator::build_graph(const std::shared_ptr<RVFunction> &func) {
    // 清空冲突图相关结构
    adj_set.clear();
    adj_list.clear();
    degree.clear();
    move_list.clear();
    worklist_moves.clear();

    // 遍历所有基本块
    for (const auto &block : func->get_blocks()) {
        // 获取该块的 live_out
        auto live_out = block->get_live_info().live_out;

        // 逆序遍历指令
        const auto &insts = block->get_insts();
        for (auto it = insts.rbegin(); it != insts.rend(); ++it) {
            const auto &inst = *it;

            // 处理 move 指令
            if (auto move_inst = std::dynamic_pointer_cast<RVMv>(inst)) {
                auto src = std::dynamic_pointer_cast<RVRegister>(move_inst->get_operands()[0]);
                auto dst = move_inst->get_def();

                if (src && dst) {
                    live_out.erase(src);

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

            // 处理定义寄存器
            auto def = inst->get_def();
            if (def) {
                std::vector<std::shared_ptr<RVRegister>> def_regs = {def};

                // 如果是调用指令，添加调用约定中的定义寄存器
                if (auto call_inst = std::dynamic_pointer_cast<RVJal>(inst)) {
                    auto call_defs = get_call_defs();
                    def_regs.insert(def_regs.end(), call_defs.begin(), call_defs.end());
                }

                // 添加所有定义寄存器到 live_out
                for (const auto &def_reg : def_regs) {
                    live_out.insert(def_reg);
                }

                // 为每个定义寄存器添加冲突边
                for (const auto &def_reg : def_regs) {
                    for (const auto &live_reg : live_out) {
                        add_edge(live_reg, def_reg);
                    }
                }

                // 从 live_out 中移除定义寄存器
                for (const auto &def_reg : def_regs) {
                    live_out.erase(def_reg);
                }
            }

            // 处理使用寄存器
            for (const auto &operand : inst->get_operands()) {
                if (auto reg = std::dynamic_pointer_cast<RVRegister>(operand)) {
                    live_out.insert(reg);
                }
            }

            // 如果是调用指令，添加调用约定中的使用寄存器
            if (auto call_inst = std::dynamic_pointer_cast<RVJal>(inst)) {
                auto call_uses = call_inst->get_uses();
                for (const auto &reg : call_uses) {
                    live_out.insert(reg);
                }
            }
        }
    }
}

void RVRegAllocator::make_worklist(const std::shared_ptr<RVFunction> &func) {
    // 首先处理 move 指令，检查源和目标是否冲突
    for (const auto &block : func->get_blocks()) {
        for (const auto &inst : block->get_insts()) {
            if (auto move_inst = std::dynamic_pointer_cast<RVMv>(inst)) {
                auto def = move_inst->get_def();
                auto src = std::dynamic_pointer_cast<RVRegister>(move_inst->get_operands()[0]);

                if (def && src) {
                    if (adj_list.find(def) != adj_list.end() && adj_list[def].find(src) != adj_list[def].end()) {
                        worklist_moves.erase(move_inst);
                        constrained_moves.insert(move_inst);
                    }
                }
            }
        }
    }

    // 分类所有虚拟寄存器
    for (const auto &block : func->get_blocks()) {
        for (const auto &inst : block->get_insts()) {
            auto def = inst->get_def();
            if (def && !def->is_precolored()) {
                auto vir_reg = std::dynamic_pointer_cast<RVVirtualRegister>(def);
                if (vir_reg) {
                    bool is_current_type = false;
                    if (current_type == RVRegister::Type::INT &&
                        vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE) {
                        is_current_type = true;
                    } else if (current_type == RVRegister::Type::FLOAT &&
                               vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
                        is_current_type = true;
                    }

                    if (is_current_type) {
                        if (degree.find(def) != degree.end() && degree[def] >= K) {
                            spill_worklist.insert(def);
                        } else if (move_related(def)) {
                            freeze_worklist.insert(def);
                        } else {
                            simplify_worklist.insert(def);
                        }
                    }
                }
            }

            for (const auto &operand : inst->get_operands()) {
                if (!operand->is_precolored()) {
                    auto vir_reg = std::dynamic_pointer_cast<RVVirtualRegister>(operand);
                    if (vir_reg) {
                        bool is_current_type = false;
                        if (current_type == RVRegister::Type::INT &&
                            vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE) {
                            is_current_type = true;
                        } else if (current_type == RVRegister::Type::FLOAT &&
                                   vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
                            is_current_type = true;
                        }

                        if (is_current_type) {
                            if (degree.find(operand) != degree.end() && degree[operand] >= K) {
                                spill_worklist.insert(operand);
                            } else if (move_related(operand)) {
                                freeze_worklist.insert(operand);
                            } else {
                                simplify_worklist.insert(operand);
                            }
                        }
                    }
                }
            }
        }
    }
}

void RVRegAllocator::main_loop(const std::shared_ptr<RVFunction> &func) {
    // 对标 Java RegAllocator 主循环
    while (!simplify_worklist.empty() || !worklist_moves.empty() || !freeze_worklist.empty() ||
           !spill_worklist.empty()) {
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
    for (const auto &m : adj_list[n]) {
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
            for (const auto &t : adjacent(v)) {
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

    for (const auto &wait_spill : spill_worklist) {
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

        for (const auto &w : adj_list[n]) {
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

    for (const auto &n : coalesced_nodes) {
        auto reg_n = std::dynamic_pointer_cast<RVRegister>(n);
        color[reg_n] = color[get_alias(reg_n)];
    }
}

void RVRegAllocator::rewrite_program(const std::shared_ptr<RVFunction> &func) {
    if (spilled_nodes.empty()) return;

    for (const auto &spilled_node : spilled_nodes) {
        auto vir_reg = std::dynamic_pointer_cast<RVVirtualRegister>(spilled_node);
        if (!vir_reg) continue;

        // 为溢出寄存器分配栈空间
        func->allocate_stack_space(vir_reg);

        // 获取所有使用该寄存器的指令
        auto users = spilled_node->get_uses();

        for (const auto &weak_user : users) {
            auto user = weak_user.lock();
            if (!user) continue;

            // 处理定义寄存器
            if (user->get_def() && user->get_def() == spilled_node) {
                auto new_def_reg =
                    RVVirtualRegister::create(func->get_next_vreg_index(), vir_reg->get_reg_type(), func);

                func->remap_virtual_register(new_def_reg, vir_reg);
                int offset = func->get_stack_offset(new_def_reg);

                if (offset > -2048 && offset <= 2048) {
                    // 直接使用偏移量
                    std::shared_ptr<RVInstruction> store_inst;
                    if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
                        store_inst = RVFsd::create(new_def_reg, RVImmediate::create(-offset), reg_info::get_sp());
                    } else {
                        store_inst = RVSd::create(new_def_reg, RVImmediate::create(-offset), reg_info::get_sp());
                    }

                    // 插入 store 指令
                    insert_instruction_after(user, store_inst);
                    user->replace_operand(spilled_node, new_def_reg);
                    func->replace_virtual_register(new_def_reg, vir_reg);
                } else {
                    // 需要辅助寄存器计算地址
                    auto assist_reg = RVVirtualRegister::create(
                        func->get_next_vreg_index(), RVVirtualRegister::RegType::INT_TYPE, func);

                    // 计算地址：assist_reg = sp + offset
                    auto li_inst = RVLi::create(RVImmediate::create(-offset), assist_reg);
                    auto add_inst = RVAdd::create(assist_reg, reg_info::get_sp(), assist_reg);

                    // 存储：store new_def_reg, 0(assist_reg)
                    std::shared_ptr<RVInstruction> store_inst;
                    if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
                        store_inst = RVFsd::create(new_def_reg, RVImmediate::create(0), assist_reg);
                    } else {
                        store_inst = RVSd::create(new_def_reg, RVImmediate::create(0), assist_reg);
                    }

                    // 插入指令
                    insert_instruction_after(user, li_inst);
                    insert_instruction_after(user, add_inst);
                    insert_instruction_after(user, store_inst);

                    user->replace_operand(spilled_node, new_def_reg);
                    func->replace_virtual_register(new_def_reg, vir_reg);
                }
            }

            // 处理操作数
            for (const auto &operand : user->get_operands()) {
                if (operand == spilled_node) {
                    auto new_use_reg =
                        RVVirtualRegister::create(func->get_next_vreg_index(), vir_reg->get_reg_type(), func);

                    func->remap_virtual_register(new_use_reg, vir_reg);
                    int offset = func->get_stack_offset(new_use_reg);

                    if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE) {
                        if (offset > -2048 && offset <= 2048) {
                            // 直接加载
                            auto load_inst =
                                RVLd::create(RVImmediate::create(-offset), reg_info::get_sp(), new_use_reg);
                            insert_instruction_before(user, load_inst);
                            user->replace_operand(spilled_node, new_use_reg);
                        } else {
                            // 需要辅助寄存器
                            auto assist_reg = RVVirtualRegister::create(
                                func->get_next_vreg_index(), RVVirtualRegister::RegType::INT_TYPE, func);

                            auto li_inst = RVLi::create(RVImmediate::create(-offset), assist_reg);
                            auto add_inst = RVAdd::create(assist_reg, reg_info::get_sp(), assist_reg);
                            auto load_inst = RVLd::create(RVImmediate::create(0), assist_reg, new_use_reg);

                            insert_instruction_before(user, li_inst);
                            insert_instruction_before(user, add_inst);
                            insert_instruction_before(user, load_inst);
                            user->replace_operand(spilled_node, new_use_reg);
                        }
                    } else {
                        if (offset > -2048 && offset <= 2048) {
                            // 直接加载浮点
                            auto load_inst =
                                RVFld::create(RVImmediate::create(-offset), reg_info::get_sp(), new_use_reg);
                            insert_instruction_before(user, load_inst);
                            user->replace_operand(spilled_node, new_use_reg);
                        } else {
                            // 需要辅助寄存器
                            auto assist_reg = RVVirtualRegister::create(
                                func->get_next_vreg_index(), RVVirtualRegister::RegType::INT_TYPE, func);

                            auto li_inst = RVLi::create(RVImmediate::create(-offset), assist_reg);
                            auto add_inst = RVAdd::create(assist_reg, reg_info::get_sp(), assist_reg);
                            auto load_inst = RVFld::create(RVImmediate::create(0), assist_reg, new_use_reg);

                            insert_instruction_before(user, li_inst);
                            insert_instruction_before(user, add_inst);
                            insert_instruction_before(user, load_inst);
                            user->replace_operand(spilled_node, new_use_reg);
                        }
                    }
                }
            }
        }
    }
}

void RVRegAllocator::decrement_degree(const std::shared_ptr<RVOperand> &m) {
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

bool RVRegAllocator::move_related(const std::shared_ptr<RVOperand> &n) { return !node_moves(n).empty(); }

std::unordered_set<std::shared_ptr<RVInstruction>> RVRegAllocator::node_moves(const std::shared_ptr<RVOperand> &n) {
    std::unordered_set<std::shared_ptr<RVInstruction>> result;
    if (move_list.find(n) != move_list.end()) {
        result = move_list[n];
    }

    std::unordered_set<std::shared_ptr<RVInstruction>> tmp_set = active_moves;
    tmp_set.insert(worklist_moves.begin(), worklist_moves.end());

    std::unordered_set<std::shared_ptr<RVInstruction>> intersection;
    for (const auto &m : result) {
        if (tmp_set.find(m) != tmp_set.end()) {
            intersection.insert(m);
        }
    }
    return intersection;
}

RVRegAllocator::OperandSet RVRegAllocator::adjacent(const std::shared_ptr<RVOperand> &n) {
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

    for (const auto &x : coalesced_nodes) {
        result.erase(x);
    }
    return result;
}

std::shared_ptr<RVRegister> RVRegAllocator::get_alias(const std::shared_ptr<RVRegister> &n) {
    if (coalesced_nodes.find(n) != coalesced_nodes.end()) {
        return get_alias(std::dynamic_pointer_cast<RVRegister>(alias[n]));
    } else {
        return n;
    }
}

void RVRegAllocator::add_worklist(const std::shared_ptr<RVRegister> &u) {
    if (!u->is_precolored() && !move_related(u) && (degree.find(u) != degree.end() && degree[u] < K)) {
        freeze_worklist.erase(u);
        simplify_worklist.insert(u);
    }
}

bool RVRegAllocator::OK(const std::shared_ptr<RVRegister> &t, const std::shared_ptr<RVRegister> &r) {
    return (degree.find(t) != degree.end() && degree[t] < K) || t->is_precolored() ||
           adj_set.find({t, r}) != adj_set.end();
}

bool RVRegAllocator::conservative(const OperandSet &nodes) {
    int k = 0;
    for (const auto &n : nodes) {
        if (degree.find(n) != degree.end() && degree[n] >= K) {
            k++;
        }
        if (k == K) {
            return false;
        }
    }
    return true;
}

void RVRegAllocator::combine(const std::shared_ptr<RVRegister> &u, const std::shared_ptr<RVRegister> &v) {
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

    for (const auto &t : adj_list[v]) {
        add_edge(std::dynamic_pointer_cast<RVRegister>(t), u);
        decrement_degree(t);
    }

    if (degree.find(u) != degree.end() && degree[u] >= K && freeze_worklist.find(u) != freeze_worklist.end()) {
        freeze_worklist.erase(u);
        spill_worklist.insert(u);
    }
}

void RVRegAllocator::freeze_moves(const std::shared_ptr<RVRegister> &u) {
    auto moves = node_moves(u);
    for (const auto &m : moves) {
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

double RVRegAllocator::get_prio_for_spill(const std::shared_ptr<RVRegister> &r) {
    // TODO: 实现更复杂的启发式算法，考虑循环因子等
    return 1.0;  // 简单实现，后续可优化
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

void RVRegAllocator::enable_moves(const OperandSet &nodes) {
    for (const auto &n : nodes) {
        auto moves = node_moves(n);
        for (const auto &m : moves) {
            if (active_moves.find(m) != active_moves.end()) {
                active_moves.erase(m);
                worklist_moves.insert(m);
            }
        }
    }
}

void RVRegAllocator::add_edge(const std::shared_ptr<RVRegister> &u, const std::shared_ptr<RVRegister> &v) {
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

void RVRegAllocator::replace_virtual_registers(const std::shared_ptr<RVFunction> &func) {
    for (const auto &block : func->get_blocks()) {
        auto &insts = const_cast<std::vector<std::shared_ptr<RVInstruction>> &>(block->get_insts());
        for (auto &inst : insts) {
            // 替换定义寄存器
            auto def = inst->get_def();
            if (def && !def->is_precolored() && color.find(def) != color.end()) {
                auto vir_reg = std::dynamic_pointer_cast<RVVirtualRegister>(def);
                if (vir_reg) {
                    if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE &&
                        current_type == RVRegister::Type::INT) {
                        auto phy_reg = reg_info::get_cpu_reg(color[def]);
                        inst->replace_def(phy_reg);
                    } else if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE &&
                               current_type == RVRegister::Type::FLOAT) {
                        auto phy_reg = reg_info::get_fpu_reg(color[def]);
                        inst->replace_def(phy_reg);
                    }
                }
            }

            // 替换操作数
            std::unordered_map<std::shared_ptr<RVOperand>, std::shared_ptr<RVOperand>> replace_map;
            for (const auto &operand : inst->get_operands()) {
                if (!operand->is_precolored()) {
                    auto vir_reg = std::dynamic_pointer_cast<RVVirtualRegister>(operand);
                    if (vir_reg) {
                        bool is_current_type = false;
                        if (current_type == RVRegister::Type::INT &&
                            vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE) {
                            is_current_type = true;
                        } else if (current_type == RVRegister::Type::FLOAT &&
                                   vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
                            is_current_type = true;
                        }

                        if (is_current_type) {
                            auto reg_operand = std::dynamic_pointer_cast<RVRegister>(operand);
                            if (reg_operand && color.find(reg_operand) != color.end()) {
                                if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE &&
                                    current_type == RVRegister::Type::INT) {
                                    auto phy_reg = reg_info::get_cpu_reg(color[reg_operand]);
                                    replace_map[operand] = phy_reg;
                                } else if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE &&
                                           current_type == RVRegister::Type::FLOAT) {
                                    auto phy_reg = reg_info::get_fpu_reg(color[reg_operand]);
                                    replace_map[operand] = phy_reg;
                                }
                            }
                        }
                    }
                }
            }

            // 执行替换
            for (const auto &kv : replace_map) {
                inst->replace_operand(kv.first, kv.second);
            }
        }
    }
}

std::vector<std::shared_ptr<RVRegister>> RVRegAllocator::get_call_defs() {
    std::vector<std::shared_ptr<RVRegister>> result;

    if (current_type == RVRegister::Type::INT) {
        // 整数寄存器：t0-t6, a0-a7, s0-s11, t3-t6
        std::vector<int> int_regs = {5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};
        std::vector<int> float_regs = {0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};

        for (int i : float_regs) {
            result.push_back(reg_info::get_fpu_reg(i));
        }
        for (int i : int_regs) {
            result.push_back(reg_info::get_cpu_reg(i));
        }
    } else {
        // 浮点寄存器：f0-f7, f10-f17, f28-f31
        std::vector<int> float_regs = {0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};

        for (int i : float_regs) {
            result.push_back(reg_info::get_fpu_reg(i));
        }
    }

    return result;
}

void RVRegAllocator::insert_instruction_before(const std::shared_ptr<RVInstruction> &target,
                                               const std::shared_ptr<RVInstruction> &new_inst) {
    // 遍历所有函数的所有基本块，找到包含 target 的基本块
    for (const auto &block : current_function->get_blocks()) {
        auto &insts = const_cast<std::vector<std::shared_ptr<RVInstruction>> &>(block->get_insts());
        auto it = std::find(insts.begin(), insts.end(), target);
        if (it != insts.end()) {
            insts.insert(it, new_inst);
            return;
        }
    }
}

void RVRegAllocator::insert_instruction_after(const std::shared_ptr<RVInstruction> &target,
                                              const std::shared_ptr<RVInstruction> &new_inst) {
    for (const auto &block : current_function->get_blocks()) {
        auto &insts = const_cast<std::vector<std::shared_ptr<RVInstruction>> &>(block->get_insts());
        auto it = std::find(insts.begin(), insts.end(), target);
        if (it != insts.end()) {
            insts.insert(it + 1, new_inst);
            return;
        }
    }
}

}  // namespace backend::riscv
