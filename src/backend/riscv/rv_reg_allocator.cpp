#include "rv_reg_allocator.hpp"

#include <algorithm>
#include <cassert>
#include <stack>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "log.hpp"
#include "rv_basic_block.hpp"
#include "rv_function.hpp"
#include "rv_instruction.hpp"
#include "rv_operand.hpp"

namespace backend::riscv {

// 析构函数，释放 live_info_map 中的 LiveInfo 指针
RVRegAllocator::~RVRegAllocator() {
    for (auto &kv : live_info_map) {
        delete kv.second;
    }
    live_info_map.clear();
}

// 工具函数：补全 use-def 链
static void update_use_def_chain(RVInstruction *inst) {
    const auto &ops = inst->get_operands();
    logger::INFO("update_use_def_chain: operands size = ", ops.size());
    for (auto *operand : ops) {
        if (operand) operand->add_use(inst);
    }
    if (auto *def = inst->get_def()) def->add_use(inst);
}

RVFunction *current_function;

void RVRegAllocator::allocate(RVModule &module) {
    // 遍历所有函数，逐个分配寄存器
    for (const auto &kv : module.get_functions()) {
        RVFunction *func = kv.second;
        if (!func->get_blocks().empty()) {
            allocate_function(func);
        }
    }
}

void RVRegAllocator::allocate_function(RVFunction *func) {
    current_function = func;
    logger::INFO("Starting register allocation for function: ", func->get_name());
    enum class Phase { NONE, FLOAT, INT };
    Phase phase = Phase::NONE;
    while (true) {
        if (phase == Phase::NONE) {
            current_type = RVRegister::Type::FLOAT;
            phase = Phase::FLOAT;
            logger::INFO("Starting FLOAT register allocation phase");
        } else if (phase == Phase::FLOAT) {
            current_type = RVRegister::Type::INT;
            phase = Phase::INT;
            logger::INFO("Starting INT register allocation phase");
        } else {
            break;
        }

        // ---- 插入保护指令逻辑 ----
        if (func->get_name() != "@main") {
            // logger:INFO(func->get_name());
            // 获取第一个基本块的指令 vector
            auto first_block = func->get_blocks().front();
            auto &first_insts = const_cast<std::vector<RVInstruction *> &>(first_block->get_insts());
            auto first_insert = first_insts.begin();
            // 收集所有返回块的 RVJr 指令插入点
            std::vector<std::pair<std::vector<RVInstruction *> *, std::vector<RVInstruction *>::iterator>> tail_nodes;
            for (auto block : func->get_blocks()) {
                auto &insts = const_cast<std::vector<RVInstruction *> &>(block->get_insts());
                if (!insts.empty()) {
                    // 逆序查找 RVJr
                    for (auto it = insts.rbegin(); it != insts.rend(); ++it) {
                        if (dynamic_cast<RVJr *>(*it)) {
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
        int iteration = 0;
        while (has_tail_call) {
            iteration++;
            logger::INFO("Register allocation iteration ",
                         iteration,
                         " for ",
                         (current_type == RVRegister::Type::FLOAT ? "FLOAT" : "INT"),
                         " registers");

            initialize(func);
            build_graph(func);
            make_worklist(func);

            logger::INFO("Starting main loop with worklist sizes - simplify: ",
                         simplify_worklist.size(),
                         ", freeze: ",
                         freeze_worklist.size(),
                         ", spill: ",
                         spill_worklist.size(),
                         ", moves: ",
                         worklist_moves.size());

            main_loop(func);
            assign_color();

            logger::INFO(
                "Coloring completed. Colored nodes: ", colored_nodes.size(), ", spilled nodes: ", spilled_nodes.size());

            // 调试：打印颜色映射中的虚拟寄存器
            logger::INFO("Debug: Color map after coloring:");
            int colored_vir_count = 0;
            for (const auto &kv : color) {
                if (auto vir = dynamic_cast<RVVirtualRegister *>(kv.first)) {
                    logger::INFO("  Virtual register in color map: ",
                                 vir->to_string(),
                                 " at address: ",
                                 (void *)vir,
                                 " -> color: ",
                                 kv.second);
                    colored_vir_count++;
                }
            }
            logger::INFO("Total virtual registers in color map: ", colored_vir_count);

            if (!spilled_nodes.empty()) {
                logger::INFO("Spilling ", spilled_nodes.size(), " nodes, rewriting program");
                rewrite_program(func);
                has_tail_call = true;
            } else {
                has_tail_call = false;
                logger::INFO("No spills needed, register allocation completed");
        // 替换虚拟寄存器为物理寄存器
        // 只对虚拟寄存器分配和替换颜色，物理寄存器直接跳过
        for (auto block : func->get_blocks()) {
            auto &insts = const_cast<std::vector<RVInstruction*> &>(block->get_insts());
            for (auto inst : insts) {
                // logger::INFO(inst->to_string());
                // 替换定义寄存器
                auto def = inst->get_def();
                auto vir_reg = dynamic_cast<RVVirtualRegister*>(def);
                if (vir_reg && color.find(vir_reg) != color.end()) {
                    if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE &&
                        current_type == RVRegister::Type::INT) {
                        logger:INFO("ok0");
                        auto phy_reg = reg_info::get_cpu_reg(color[vir_reg]);
                        inst->replace_def(phy_reg);
                    } else if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE &&
                               current_type == RVRegister::Type::FLOAT) {
                        auto phy_reg = reg_info::get_fpu_reg(color[vir_reg]);
                        inst->replace_def(phy_reg);
                    }
                }

                // 替换操作数
                std::unordered_map<RVOperand*, RVOperand*> replace_map;
                for (auto operand : inst->get_operands()) {
                    auto vir_op = dynamic_cast<RVVirtualRegister*>(operand);
                    if (vir_op && color.find(vir_op) != color.end()) {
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
                                logger::INFO("ok1");
                                auto phy_reg = reg_info::get_cpu_reg(color[vir_op]);
                                replace_map[operand] = phy_reg;
                            } else if (vir_op->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE &&
                                       current_type == RVRegister::Type::FLOAT) {
                                auto phy_reg = reg_info::get_fpu_reg(color[vir_op]);
                                replace_map[operand] = phy_reg;
                // 替换虚拟寄存器为物理寄存器 - 在颜色分配完成后立即进行
                // 只对虚拟寄存器分配和替换颜色，物理寄存器直接跳过
                logger::INFO("Replacing virtual registers with physical registers");
                int replaced_count = 0;
                logger::INFO("Color map size: ", color.size());
                for (auto block : func->get_blocks()) {
                    auto &insts = const_cast<std::vector<RVInstruction *> &>(block->get_insts());
                    for (auto inst : insts) {
                        // logger::INFO(inst->to_string());
                        // 替换定义寄存器
                        auto def = inst->get_def();
                        auto vir_reg = dynamic_cast<RVVirtualRegister *>(def);
                        if (vir_reg) {
                            logger::INFO(
                                "Found virtual register def: ", vir_reg->to_string(), " at address: ", (void *)vir_reg);
                            if (color.find(vir_reg) != color.end()) {
                                logger::INFO("Virtual register has color: ", color[vir_reg]);
                                if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE &&
                                    current_type == RVRegister::Type::INT) {
                                    logger::INFO("Replacing INT virtual register with physical register");
                                    auto phy_reg = reg_info::get_cpu_reg(color[vir_reg]);
                                    inst->replace_def(phy_reg);
                                    replaced_count++;
                                } else if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE &&
                                           current_type == RVRegister::Type::FLOAT) {
                                    logger::INFO("Replacing FLOAT virtual register with physical register");
                                    auto phy_reg = reg_info::get_fpu_reg(color[vir_reg]);
                                    inst->replace_def(phy_reg);
                                    replaced_count++;
                                } else {
                                    logger::INFO(
                                        "Virtual register type mismatch - reg_type: ",
                                        (vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE ? "INT"
                                                                                                         : "FLOAT"),
                                        ", current_type: ",
                                        (current_type == RVRegister::Type::INT ? "INT" : "FLOAT"));
                                }
                            } else {
                                logger::INFO("Virtual register has no color assigned");
                                // 打印所有已着色的虚拟寄存器
                                logger::INFO("Colored virtual registers:");
                                int colored_vir_count = 0;
                                for (const auto &kv : color) {
                                    if (auto vir = dynamic_cast<RVVirtualRegister *>(kv.first)) {
                                        logger::INFO("  ",
                                                     vir->to_string(),
                                                     " at address: ",
                                                     (void *)vir,
                                                     " -> color: ",
                                                     kv.second);
                                        colored_vir_count++;
                                    }
                                }
                                logger::INFO("Total colored virtual registers: ", colored_vir_count);

                                // 打印所有color map中的条目
                                logger::INFO("All color map entries:");
                                for (const auto &kv : color) {
                                    logger::INFO("  ",
                                                 kv.first->to_string(),
                                                 " at address: ",
                                                 (void *)kv.first,
                                                 " -> color: ",
                                                 kv.second);
                                }

                                // 尝试通过字符串匹配找到对应的虚拟寄存器
                                logger::INFO("Trying to find matching virtual register by name...");
                                std::string target_name = vir_reg->to_string();
                                for (const auto &kv : color) {
                                    if (auto vir = dynamic_cast<RVVirtualRegister *>(kv.first)) {
                                        if (vir->to_string() == target_name) {
                                            logger::INFO("Found matching virtual register by name: ",
                                                         target_name,
                                                         " at address: ",
                                                         (void *)vir,
                                                         " with color: ",
                                                         kv.second);
                                            // 使用找到的颜色进行替换
                                            if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE &&
                                                current_type == RVRegister::Type::INT) {
                                                logger::INFO(
                                                    "Replacing INT virtual register with physical register using "
                                                    "matched "
                                                    "color");
                                                auto phy_reg = reg_info::get_cpu_reg(kv.second);
                                                inst->replace_def(phy_reg);
                                                replaced_count++;
                                            } else if (vir_reg->get_reg_type() ==
                                                           RVVirtualRegister::RegType::FLOAT_TYPE &&
                                                       current_type == RVRegister::Type::FLOAT) {
                                                logger::INFO(
                                                    "Replacing FLOAT virtual register with physical register using "
                                                    "matched "
                                                    "color");
                                                auto phy_reg = reg_info::get_fpu_reg(kv.second);
                                                inst->replace_def(phy_reg);
                                                replaced_count++;
                                            }
                                            break;
                                        }
                                    }
                                }
                            }
                        }

                        // 替换操作数
                        std::unordered_map<RVOperand *, RVOperand *> replace_map;
                        for (auto operand : inst->get_operands()) {
                            auto vir_op = dynamic_cast<RVVirtualRegister *>(operand);
                            if (vir_op) {
                                bool is_current_type = false;
                                if (current_type == RVRegister::Type::INT &&
                                    vir_op->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE) {
                                    is_current_type = true;
                                } else if (current_type == RVRegister::Type::FLOAT &&
                                           vir_op->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
                                    is_current_type = true;
                                }
                                if (is_current_type) {
                                    if (color.find(vir_op) != color.end()) {
                                        // 直接找到颜色
                                        if (vir_op->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE &&
                                            current_type == RVRegister::Type::INT) {
                                            logger::INFO("Replacing INT operand with physical register");
                                            auto phy_reg = reg_info::get_cpu_reg(color[vir_op]);
                                            replace_map[operand] = phy_reg;
                                        } else if (vir_op->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE &&
                                                   current_type == RVRegister::Type::FLOAT) {
                                            logger::INFO("Replacing FLOAT operand with physical register");
                                            auto phy_reg = reg_info::get_fpu_reg(color[vir_op]);
                                            replace_map[operand] = phy_reg;
                                        }
                                    } else {
                                        // 尝试通过字符串匹配找到对应的虚拟寄存器
                                        logger::INFO("Trying to find matching virtual register operand by name...");
                                        std::string target_name = vir_op->to_string();
                                        for (const auto &kv : color) {
                                            if (auto vir = dynamic_cast<RVVirtualRegister *>(kv.first)) {
                                                if (vir->to_string() == target_name) {
                                                    logger::INFO("Found matching virtual register operand by name: ",
                                                                 target_name,
                                                                 " at address: ",
                                                                 (void *)vir,
                                                                 " with color: ",
                                                                 kv.second);
                                                    // 使用找到的颜色进行替换
                                                    if (vir_op->get_reg_type() ==
                                                            RVVirtualRegister::RegType::INT_TYPE &&
                                                        current_type == RVRegister::Type::INT) {
                                                        logger::INFO(
                                                            "Replacing INT operand with physical register using "
                                                            "matched color");
                                                        auto phy_reg = reg_info::get_cpu_reg(kv.second);
                                                        replace_map[operand] = phy_reg;
                                                    } else if (vir_op->get_reg_type() ==
                                                                   RVVirtualRegister::RegType::FLOAT_TYPE &&
                                                               current_type == RVRegister::Type::FLOAT) {
                                                        logger::INFO(
                                                            "Replacing FLOAT operand with physical register using "
                                                            "matched "
                                                            "color");
                                                        auto phy_reg = reg_info::get_fpu_reg(kv.second);
                                                        replace_map[operand] = phy_reg;
                                                    }
                                                    break;
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        // 执行替换
                        for (const auto &kv : replace_map) {
                            inst->replace_operands(kv.first, kv.second);
                            replaced_count++;
                        }
                    }
                }
                logger::INFO("Replaced ", replaced_count, " virtual registers with physical registers");
            }
        }
    }
}

void RVRegAllocator::initialize(RVFunction *func) {
    logger::INFO("Initializing register allocator for ",
                 (current_type == RVRegister::Type::FLOAT ? "FLOAT" : "INT"),
                 " registers");
    // 先进行活跃信息分析，填充live_info_map
    func->liveness_analysis();
    for (auto &kv : live_info_map) {
        delete kv.second;
    }
    live_info_map.clear();
    for (auto block : func->get_blocks()) {
        LiveInfo *info = new LiveInfo();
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

    for (auto reg : cpu_regs) {
        colored_nodes.insert(reg);
        color[reg] = reg->get_phys_id();
        degree[reg] = 0x7fffffff;  // INF
    }

    for (auto reg : fpu_regs) {
        colored_nodes.insert(reg);
        color[reg] = reg->get_phys_id();
        degree[reg] = 0x7fffffff;  // INF
    }

    logger::INFO("Initialized ", cpu_regs.size(), " CPU registers and ", fpu_regs.size(), " FPU registers");
}

void RVRegAllocator::gen_protection_move(
    std::vector<RVInstruction *> &head_insts,
    std::vector<RVInstruction *>::iterator head_insert,
    const std::vector<std::pair<std::vector<RVInstruction *> *, std::vector<RVInstruction *>::iterator>> &tail_nodes,
    RVFunction *func) const {
    // 需要保护的寄存器列表：s0, s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11
    std::vector<int> protected_regs = {8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27};
    for (int index : protected_regs) {
        if (current_type == RVRegister::Type::INT) {
            // 整数寄存器保护
            auto *phy_reg = reg_info::get_cpu_reg(index);
<<<<<<< HEAD
            auto *vir_reg = RVVirtualRegister::create(func->get_next_vreg_index(), RVVirtualRegister::RegType::INT_TYPE, func);
=======
            auto *vir_reg =
                RVVirtualRegister::create(func->get_next_vreg_index(), RVVirtualRegister::RegType::INT_TYPE, func);
>>>>>>> origin/backend_riscv_1_graph_noSharePtr
            // 在函数开头插入 mv phy_reg, vir_reg
            auto *mv_in = RVMv::create(phy_reg, vir_reg);
            head_insts.insert(head_insert, mv_in);
            update_use_def_chain(mv_in);
            // 在每个返回块前插入 mv vir_reg, phy_reg
            for (const auto &tail : tail_nodes) {
                auto *mv_out = RVMv::create(vir_reg, phy_reg);
                tail.first->insert(tail.second, mv_out);
                update_use_def_chain(mv_out);
            }
        } else {
            // 浮点寄存器保护
            auto *phy_reg = reg_info::get_fpu_reg(index);
<<<<<<< HEAD
            auto *vir_reg = RVVirtualRegister::create(func->get_next_vreg_index(), RVVirtualRegister::RegType::FLOAT_TYPE, func);
=======
            auto *vir_reg =
                RVVirtualRegister::create(func->get_next_vreg_index(), RVVirtualRegister::RegType::FLOAT_TYPE, func);
>>>>>>> origin/backend_riscv_1_graph_noSharePtr
            // 在函数开头插入 fmv phy_reg, vir_reg
            auto *fmv_in = RVFmv_s::create(phy_reg, vir_reg);
            head_insts.insert(head_insert, fmv_in);
            update_use_def_chain(fmv_in);
            // 在每个返回块前插入 fmv vir_reg, phy_reg
            for (const auto &tail : tail_nodes) {
                auto *fmv_out = RVFmv_s::create(vir_reg, phy_reg);
                tail.first->insert(tail.second, fmv_out);
                update_use_def_chain(fmv_out);
            }
        }
    }
}

void RVRegAllocator::build_graph(RVFunction *func) {
    logger::INFO(
        "Building interference graph for ", (current_type == RVRegister::Type::FLOAT ? "FLOAT" : "INT"), " registers");
    // 清空冲突图相关结构
    adj_set.clear();
    adj_list.clear();
    degree.clear();
    move_list.clear();
    worklist_moves.clear();

    // 遍历所有基本块
    for (auto block : func->get_blocks()) {
        // 获取该块的 live_out
        auto live_out = block->get_live_info().live_out;

        // 逆序遍历指令
        const auto &insts = block->get_insts();
        for (auto it = insts.rbegin(); it != insts.rend(); ++it) {
            const auto &inst = *it;

            // 处理 move 指令
            if (auto move_inst = dynamic_cast<RVMv *>(inst)) {
                auto dst = move_inst->get_def();
                auto src = dynamic_cast<RVRegister *>(move_inst->get_operands()[1]);

                if (src && dst) {
                    live_out.erase(src);

                    if (move_list.find(src) == move_list.end()) {
                        move_list[src] = std::unordered_set<RVInstruction *>();
                    }
                    if (move_list.find(dst) == move_list.end()) {
                        move_list[dst] = std::unordered_set<RVInstruction *>();
                    }

                    move_list[src].insert(move_inst);
                    move_list[dst].insert(move_inst);
                    worklist_moves.insert(move_inst);
                }
            }

            // 处理定义寄存器
            auto def = inst->get_def();
            if (def) {
                std::vector<RVOperand *> def_regs = {def};

                // 如果是调用指令，添加调用约定中的定义寄存器
                if (auto call_inst = dynamic_cast<RVJal *>(inst)) {
                    auto call_defs = get_call_defs();
                    def_regs.insert(def_regs.end(), call_defs.begin(), call_defs.end());
                }

                // 添加所有定义寄存器到 live_out
                for (auto def_reg : def_regs) {
                    live_out.insert(def_reg);
                }

                // 为每个定义寄存器添加冲突边
                for (auto def_reg : def_regs) {
                    for (auto live_reg : live_out) {
                        add_edge(live_reg, def_reg);
                    }
                }

                // 从 live_out 中移除定义寄存器
                for (auto def_reg : def_regs) {
                    live_out.erase(def_reg);
                }
            }

            // 处理使用寄存器
            for (auto operand : inst->get_operands()) {
                if (auto reg = dynamic_cast<RVRegister *>(operand)) {
                    live_out.insert(reg);
                }
            }

            // 如果是调用指令，添加调用约定中的使用寄存器
            if (auto call_inst = dynamic_cast<RVJal *>(inst)) {
                auto call_uses = call_inst->get_operands();
                for (auto reg : call_uses) {
                    live_out.insert(reg);
                }
            }
        }
    }
}

void RVRegAllocator::make_worklist(RVFunction *func) {
    logger::INFO("Making worklist for register allocation");
    // 首先处理 move 指令，检查源和目标是否冲突
    for (auto block : func->get_blocks()) {
        const auto &insts = block->get_insts();
        for (auto it = insts.rbegin(); it != insts.rend(); ++it) {
            const auto &inst = *it;
            if (auto move_inst = dynamic_cast<RVMv *>(inst)) {
                auto def = move_inst->get_def();
                auto src = dynamic_cast<RVRegister *>(move_inst->get_operands()[1]);

                if (def && src) {
                    if (adj_list.find(def) == adj_list.end()) {
                        adj_list[def] = OperandSet();  // 先插入空集合
                    }
                    if (adj_list[def].find(src) != adj_list[def].end()) {
                        worklist_moves.erase(move_inst);
                        constrained_moves.insert(move_inst);
                    }
                }
            }
        }
    }

    // 分类所有虚拟寄存器，直接遍历集合
    logger::INFO("Processing virtual registers for current type: ",
                 (current_type == RVRegister::Type::FLOAT ? "FLOAT" : "INT"));
    int total_vir_regs = 0;
    int current_type_regs = 0;
    for (auto vir_reg : func->get_all_vir_reg_used()) {
        total_vir_regs++;
        logger::INFO("Checking virtual register: ",
                     vir_reg->to_string(),
                     " type: ",
                     (vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE ? "INT" : "FLOAT"));
        if (!vir_reg->is_precolored()) {
            bool is_current_type = false;
            if (current_type == RVRegister::Type::INT &&
                vir_reg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE) {
                is_current_type = true;
            } else if (current_type == RVRegister::Type::FLOAT &&
                       vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
                is_current_type = true;
            }
            if (is_current_type) {
                current_type_regs++;
                logger::INFO("Adding virtual register to worklist: ", vir_reg->to_string());
                if (degree.find(vir_reg) != degree.end() && degree[vir_reg] >= K) {
                    logger::INFO("Adding to spill worklist");
                    spill_worklist.insert(vir_reg);
                } else if (move_related(vir_reg)) {
                    logger::INFO("Adding to freeze worklist");
                    freeze_worklist.insert(vir_reg);
                } else {
                    logger::INFO("Adding to simplify worklist");
                    simplify_worklist.insert(vir_reg);
                }
            } else {
                logger::INFO("Skipping virtual register - type mismatch");
            }
        } else {
            logger::INFO("Skipping precolored register");
        }
    }
    logger::INFO("Total virtual registers: ", total_vir_regs, ", current type registers: ", current_type_regs);
}

void RVRegAllocator::main_loop(RVFunction *func) {
    int step = 0;
    while (!simplify_worklist.empty() || !worklist_moves.empty() || !freeze_worklist.empty() ||
           !spill_worklist.empty()) {
        step++;
        logger::INFO("Main loop step ",
                     step,
                     " - simplify: ",
                     simplify_worklist.size(),
                     ", moves: ",
                     worklist_moves.size(),
                     ", freeze: ",
                     freeze_worklist.size(),
                     ", spill: ",
                     spill_worklist.size());

        if (!simplify_worklist.empty()) {
            logger::INFO("Performing simplify operation");
            simplify();
        } else if (!worklist_moves.empty()) {
            logger::INFO("Performing coalesce operation");
            coalesce();
        } else if (!freeze_worklist.empty()) {
            logger::INFO("Performing freeze operation");
            freeze();
        } else if (!spill_worklist.empty()) {
            logger::INFO("Performing select_spill operation");
            select_spill();
        }
    }
    logger::INFO("Main loop completed after ", step, " steps");
}

void RVRegAllocator::simplify() {
    // 弹出一个节点，压入 select_stack
    auto n = *simplify_worklist.begin();
    simplify_worklist.erase(n);
    select_stack.push(n);
    logger::INFO("Simplified node with degree ", degree[n], ", select_stack size: ", select_stack.size());
    if (auto vir = dynamic_cast<RVVirtualRegister *>(n)) {
        logger::INFO("Pushed virtual register to select stack: ", vir->to_string(), " at address: ", (void *)vir);
    }
    // 对所有邻接节点调用 decrement_degree
    for (auto m : adj_list[n]) {
        decrement_degree(m);
    }
}

void RVRegAllocator::coalesce() {
    auto m = *worklist_moves.begin();
    worklist_moves.erase(m);

    auto x = get_alias(m->get_def());
    auto y = get_alias(dynamic_cast<RVRegister *>(m->get_operands()[1]));

    logger::INFO("Attempting to coalesce move instruction");

    RVOperand *u, *v;
    if (y->is_precolored()) {
        u = y;
        v = x;
    } else {
        u = x;
        v = y;
    }

    if (u == v) {
        logger::INFO("Coalescing same node - move added to coalesced_moves");
        coalesced_moves.insert(m);
        add_worklist(u);
    } else if (v->is_precolored() || adj_set.find({u, v}) != adj_set.end()) {
        logger::INFO("Move is constrained - added to constrained_moves");
        constrained_moves.insert(m);
        add_worklist(u);
        add_worklist(v);
    } else {
        bool flag = true;
        if (u->is_precolored()) {
            for (auto t : adjacent(v)) {
                flag = flag && OK(t, u);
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
            logger::INFO("Coalescing successful - combining nodes");
            coalesced_moves.insert(m);
            combine(u, v);
            add_worklist(u);
        } else {
            logger::INFO("Coalescing failed - move added to active_moves");
            active_moves.insert(m);
        }
    }
}

void RVRegAllocator::freeze() {
    auto u = *freeze_worklist.begin();
    freeze_worklist.erase(u);
    simplify_worklist.insert(u);
    logger::INFO("Freezing node with degree ", degree[u]);
    freeze_moves(dynamic_cast<RVRegister *>(u));
}

void RVRegAllocator::select_spill() {
    RVRegister *m = nullptr;
    bool first = true;

    for (auto wait_spill : spill_worklist) {
        auto v_cmp = dynamic_cast<RVRegister *>(wait_spill);
        if (first) {
            m = v_cmp;
            first = false;
        } else if (get_prio_for_spill(v_cmp) < get_prio_for_spill(m)) {
            m = v_cmp;
        }
    }

    logger::INFO("Selected node for spilling with degree ", degree[m]);
    spill_worklist.erase(m);
    simplify_worklist.insert(m);
    freeze_moves(m);
}

void RVRegAllocator::assign_color() {
    logger::INFO("Starting color assignment for ", select_stack.size(), " nodes");
    int colored_count = 0;
    int spilled_count = 0;

    while (!select_stack.empty()) {
        auto n = select_stack.top();
        select_stack.pop();

        auto ok_colors = init_ok_colors();

        if (adj_list.find(n) == adj_list.end()) {
            adj_list[n] = OperandSet();
        }

        for (auto w : adj_list[n]) {
            auto alias_w = get_alias(dynamic_cast<RVRegister *>(w));
            if (alias_w->is_precolored() || colored_nodes.find(alias_w) != colored_nodes.end()) {
                ok_colors.erase(color[alias_w]);
            }
        }

        if (ok_colors.empty()) {
            logger::INFO("Node spilled - no available colors");
            spilled_nodes.insert(n);
            spilled_count++;
        } else {
            colored_nodes.insert(dynamic_cast<RVRegister *>(n));
            auto c = *ok_colors.begin();
            color[n] = c;  // 直接使用原始节点作为键
            logger::INFO("Node colored with color ", c);
            if (auto vir = dynamic_cast<RVVirtualRegister *>(n)) {
                logger::INFO(
                    "Colored virtual register: ", vir->to_string(), " at address: ", (void *)vir, " with color: ", c);
            }
            colored_count++;
        }
    }

    logger::INFO("Color assignment completed - colored: ", colored_count, ", spilled: ", spilled_count);

    // 调试：打印coalesced_nodes中的内容
    logger::INFO("Debug: Coalesced nodes count: ", coalesced_nodes.size());
    for (auto n : coalesced_nodes) {
        if (auto vir = dynamic_cast<RVVirtualRegister *>(n)) {
            logger::INFO("  Coalesced virtual register: ", vir->to_string(), " at address: ", (void *)vir);
        }
    }

    for (auto n : coalesced_nodes) {
        auto reg_n = dynamic_cast<RVRegister *>(n);
        color[reg_n] = color[get_alias(reg_n)];
        logger::INFO("Coalesced node assigned color from alias");
    }

    // 调试：打印coalescing后的颜色映射
    logger::INFO("Debug: Color map after coalescing:");
    int colored_vir_count_after = 0;
    for (const auto &kv : color) {
        if (auto vir = dynamic_cast<RVVirtualRegister *>(kv.first)) {
            logger::INFO("  Virtual register in color map after coalescing: ",
                         vir->to_string(),
                         " at address: ",
                         (void *)vir,
                         " -> color: ",
                         kv.second);
            colored_vir_count_after++;
        }
    }
    logger::INFO("Total virtual registers in color map after coalescing: ", colored_vir_count_after);
}

void RVRegAllocator::rewrite_program(RVFunction *func) {
    if (spilled_nodes.empty()) return;

    logger::INFO("Rewriting program for ", spilled_nodes.size(), " spilled nodes");

    for (auto spilled_node : spilled_nodes) {
        auto vir_reg = dynamic_cast<RVVirtualRegister *>(spilled_node);
        if (!vir_reg) continue;

        logger::INFO("Rewriting spilled virtual register");
        // 为溢出寄存器分配栈空间
        func->allocate_stack_space(vir_reg);

        // 获取所有使用该寄存器的指令
        auto users = spilled_node->get_uses();

        for (auto *user : users) {
            // 处理定义寄存器
            if (user->get_def() && user->get_def() == spilled_node) {
                auto *new_def_reg =
                    RVVirtualRegister::create(func->get_next_vreg_index(), vir_reg->get_reg_type(), func);

                func->remap_virtual_register(new_def_reg, vir_reg);
                int offset = func->get_stack_offset(new_def_reg);

                if (offset > -2048 && offset <= 2048) {
                    // 直接使用偏移量
<<<<<<< HEAD
                    RVInstruction* store_inst;
                    if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
=======
                    RVInstruction *store_inst;
                    if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
>>>>>>> origin/backend_riscv_1_graph_noSharePtr
                        store_inst = RVFsd::create(new_def_reg, RVImmediate::create(-offset), reg_info::get_sp());
                    } else {
                        store_inst = RVSd::create(new_def_reg, RVImmediate::create(-offset), reg_info::get_sp());
                    }

                    // 维护 use-def 链
                    new_def_reg->add_use(store_inst);
                    // 插入 store 指令
                    insert_instruction_after(user, store_inst);
                    update_use_def_chain(store_inst);
                    user->replace_def(new_def_reg);
                    func->replace_virtual_register(new_def_reg, vir_reg);
                } else {
                    // 需要辅助寄存器计算地址
                    auto assist_reg = RVVirtualRegister::create(
                        func->get_next_vreg_index(), RVVirtualRegister::RegType::INT_TYPE, func);

                    // 计算地址：assist_reg = sp + offset
                    auto li_inst = RVLi::create(RVImmediate::create(-offset), assist_reg);
                    auto add_inst = RVAdd::create(assist_reg, reg_info::get_sp(), assist_reg);

                    // 存储：store new_def_reg, 0(assist_reg)
<<<<<<< HEAD
                    RVInstruction* store_inst;
                    if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
=======
                    RVInstruction *store_inst;
                    if (vir_reg->get_reg_type() == RVVirtualRegister::RegType::FLOAT_TYPE) {
>>>>>>> origin/backend_riscv_1_graph_noSharePtr
                        store_inst = RVFsd::create(new_def_reg, RVImmediate::create(0), assist_reg);
                    } else {
                        store_inst = RVSd::create(new_def_reg, RVImmediate::create(0), assist_reg);
                    }

                    // 插入指令并维护use-def链, 由于逐条插入, 要倒序插入
                    assist_reg->add_use(add_inst);
                    assist_reg->add_use(store_inst);
                    insert_instruction_after(user, store_inst);
                    update_use_def_chain(store_inst);
                    insert_instruction_after(user, add_inst);
                    update_use_def_chain(add_inst);
                    insert_instruction_after(user, li_inst);
                    update_use_def_chain(li_inst);

                    user->replace_def(new_def_reg);
                    func->replace_virtual_register(new_def_reg, vir_reg);
                }
            }

            // 处理操作数
            for (auto operand : user->get_operands()) {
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
                            new_use_reg->add_use(load_inst);
                            insert_instruction_before(user, load_inst);
                            update_use_def_chain(load_inst);
                            user->replace_operands(spilled_node, new_use_reg);
                        } else {
                            // 这里为什么不需要辅助寄存器, 而是直接使用new_use_reg
                            auto assist_reg = RVVirtualRegister::create(
                                func->get_next_vreg_index(), RVVirtualRegister::RegType::INT_TYPE, func);

                            auto li_inst = RVLi::create(RVImmediate::create(-offset), new_use_reg);
                            auto add_inst = RVAdd::create(new_use_reg, reg_info::get_sp(), new_use_reg);
                            auto load_inst = RVLd::create(RVImmediate::create(0), new_use_reg, new_use_reg);

                            new_use_reg->add_use(li_inst);
                            new_use_reg->add_use(load_inst);
                            insert_instruction_before(user, li_inst);
                            update_use_def_chain(li_inst);
                            insert_instruction_before(user, add_inst);
                            update_use_def_chain(add_inst);
                            insert_instruction_before(user, load_inst);
                            update_use_def_chain(load_inst);
                            user->replace_operands(spilled_node, new_use_reg);
                        }
                    } else {
                        if (offset > -2048 && offset <= 2048) {
                            // 直接加载浮点
                            auto load_inst =
                                RVFld::create(RVImmediate::create(-offset), reg_info::get_sp(), new_use_reg);
                            new_use_reg->add_use(load_inst);
                            insert_instruction_before(user, load_inst);
                            update_use_def_chain(load_inst);
                            user->replace_operands(spilled_node, new_use_reg);
                        } else {
                            // 需要辅助寄存器
                            auto assist_reg = RVVirtualRegister::create(
                                func->get_next_vreg_index(), RVVirtualRegister::RegType::INT_TYPE, func);

                            auto li_inst = RVLi::create(RVImmediate::create(-offset), assist_reg);
                            auto add_inst = RVAdd::create(assist_reg, reg_info::get_sp(), assist_reg);
                            auto load_inst = RVFld::create(RVImmediate::create(0), assist_reg, new_use_reg);

                            assist_reg->add_use(add_inst);
                            assist_reg->add_use(load_inst);
                            insert_instruction_before(user, li_inst);
                            update_use_def_chain(li_inst);
                            insert_instruction_before(user, add_inst);
                            update_use_def_chain(add_inst);
                            insert_instruction_before(user, load_inst);
                            update_use_def_chain(load_inst);
                            user->replace_operands(spilled_node, new_use_reg);
                        }
                    }
                    user->replace_operands(spilled_node, new_use_reg);  // 这里为什么还要再替换一次
                }
            }
        }
        // 清空溢出节点的use链，防止重复处理
        spilled_node->clear_uses();
    }
}

void RVRegAllocator::decrement_degree(RVOperand *m) {
    degree[m]--;
    if (degree[m] == K - 1) {
        adjacent(m).insert(m);
        spill_worklist.erase(m);
        if (move_related(m)) {
            freeze_worklist.insert(m);
        } else {
            simplify_worklist.insert(m);
        }
    }
}

bool RVRegAllocator::move_related(RVOperand *n) { return !node_moves(n).empty(); }

std::unordered_set<RVInstruction *> RVRegAllocator::node_moves(RVOperand *n) {
    std::unordered_set<RVInstruction *> result;
    if (move_list.find(n) != move_list.end()) {
        result = move_list[n];
    }

    std::unordered_set<RVInstruction *> tmp_set = active_moves;
    tmp_set.insert(worklist_moves.begin(), worklist_moves.end());

    std::unordered_set<RVInstruction *> intersection;
    for (auto m : result) {
        if (tmp_set.find(m) != tmp_set.end()) {
            intersection.insert(m);
        }
    }
    return intersection;
}

RVRegAllocator::OperandSet RVRegAllocator::adjacent(RVOperand *n) {
    OperandSet result;
    if (adj_list.find(n) != adj_list.end()) {
        result = adj_list[n];
    }

    // select_stack 不能直接范围for，需拷贝遍历
    std::stack<RVOperand *> tmp_stack = select_stack;
    while (!tmp_stack.empty()) {
        result.erase(tmp_stack.top());
        tmp_stack.pop();
    }

    for (auto x : coalesced_nodes) {
        result.erase(x);
    }
    return result;
}

RVOperand *RVRegAllocator::get_alias(RVOperand *n) {
    if (coalesced_nodes.find(n) != coalesced_nodes.end()) {
        return get_alias(dynamic_cast<RVOperand *>(alias[n]));
    } else {
        return n;
    }
}

void RVRegAllocator::add_worklist(RVOperand *u) {
    if (!u->is_precolored() && !move_related(u) && (degree.find(u) != degree.end() && degree[u] < K)) {
        freeze_worklist.erase(u);
        simplify_worklist.insert(u);
    }
}

bool RVRegAllocator::OK(RVOperand *t, RVOperand *r) {
    return (degree.find(t) != degree.end() ? degree[t] : 0) < K || t->is_precolored() ||
           adj_set.find({t, r}) != adj_set.end();
}

bool RVRegAllocator::conservative(const OperandSet &nodes) {
    int k = 0;
    for (auto n : nodes) {
        if (degree.find(n) != degree.end() && degree[n] >= K) {
            k++;
        }
        if (k == K) {
            return false;
        }
    }
    return true;
}

void RVRegAllocator::combine(RVOperand *u, RVOperand *v) {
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

    if (adj_list.find(v) != adj_list.end()) {
        for (auto t : adj_list[v]) {
            add_edge(dynamic_cast<RVRegister *>(t), u);
            decrement_degree(t);
        }
    }

    if (degree.find(u) != degree.end() && degree[u] >= K && freeze_worklist.find(u) != freeze_worklist.end()) {
        freeze_worklist.erase(u);
        spill_worklist.insert(u);
    }
}

void RVRegAllocator::freeze_moves(RVRegister *u) {
    auto moves = node_moves(u);
    for (auto m : moves) {
        auto x = m->get_def();
        auto y = dynamic_cast<RVRegister *>(m->get_operands()[1]);
        RVOperand *v;

        if (get_alias(y) == get_alias(u)) {
            v = get_alias(x);
        } else {
            v = get_alias(y);
        }

        active_moves.erase(m);
        frozen_moves.insert(m);

        if (node_moves(v).empty() && (degree.find(v) != degree.end() ? degree[v] : 0) < K) {
            freeze_worklist.erase(v);
            simplify_worklist.insert(v);
        }
    }
}

double RVRegAllocator::get_prio_for_spill(RVRegister *r) {
    // TODO: 实现更复杂的启发式算法，考虑循环因子等
    return 1.0;  // 简单实现，后续可优化
}

std::unordered_set<int> RVRegAllocator::init_ok_colors() const {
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
    for (auto *n : nodes) {
        auto moves = node_moves(n);
        for (auto *m : moves) {
            if (active_moves.find(m) != active_moves.end()) {
                active_moves.erase(m);
                worklist_moves.insert(m);
            }
        }
    }
}

void RVRegAllocator::add_edge(RVOperand *u, RVOperand *v) {
    // 确保u v是同一类型的寄存器（float或者int）
    bool u_is_int_type = false, v_is_int_type = false;

    // u
<<<<<<< HEAD
    if (auto *u_reg = dynamic_cast<RVRegister*>(u)) {
        u_is_int_type = (u_reg->get_type() == RVRegister::Type::INT);
    } else if (auto *u_vreg = dynamic_cast<RVVirtualRegister*>(u)) {
        u_is_int_type = (u_vreg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE);
    }
    // v
    if (auto *v_reg = dynamic_cast<RVRegister*>(v)) {
        v_is_int_type = (v_reg->get_type() == RVRegister::Type::INT);
    } else if (auto *v_vreg = dynamic_cast<RVVirtualRegister*>(v)) {
        v_is_int_type = (v_vreg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE);
=======
    if (auto u_reg = dynamic_cast<RVRegister *>(u)) {
        u_is_int_type = (u_reg->get_type() == RVRegister::Type::INT);
    } else if (auto u_vreg = dynamic_cast<RVVirtualRegister *>(u)) {
        u_is_int_type = (u_vreg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE);
    }
    // v
    if (auto v_reg = dynamic_cast<RVRegister *>(v)) {
        v_is_int_type = (v_reg->get_type() == RVRegister::Type::INT);
    } else if (auto v_vreg = dynamic_cast<RVVirtualRegister *>(v)) {
        v_is_int_type = (v_vreg->get_reg_type() == RVVirtualRegister::RegType::INT_TYPE);
>>>>>>> origin/backend_riscv_1_graph_noSharePtr
    }

    bool is_same_type = u_is_int_type == v_is_int_type;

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

        logger::INFO("Added interference edge between nodes");
    }
}

std::vector<RVRegister *> RVRegAllocator::get_call_defs() const {
    std::vector<RVRegister *> result;

    if (current_type == RVRegister::Type::INT) {
        // 整数寄存器：t0-t6, a0-a7, s0-s11, t3-t6
        const std::vector<int> int_regs = {1, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31}; // !!!这里是否可以加入1?即加入ra?
        const std::vector<int> float_regs = {0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};

        for (const int i : float_regs) {
            result.push_back(reg_info::get_fpu_reg(i));
        }
        for (const int i : int_regs) {
            result.push_back(reg_info::get_cpu_reg(i));
        }
    } else {
        // 浮点寄存器：f0-f7, f10-f17, f28-f31
        const std::vector<int> float_regs = {0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};

        for (const int i : float_regs) {
            result.push_back(reg_info::get_fpu_reg(i));
        }
    }

    return result;
}

<<<<<<< HEAD
void RVRegAllocator::insert_instruction_before(const RVInstruction * target,
                                               RVInstruction* new_inst) {
    // 遍历找到包含 target 的基本块
    for (auto *block : current_function->get_blocks()) {
        auto &insts = const_cast<std::vector<RVInstruction*> &>(block->get_insts());
        if (auto it = std::find(insts.begin(), insts.end(), target); it != insts.end()) {
=======
void RVRegAllocator::insert_instruction_before(RVInstruction *target, RVInstruction *new_inst) {
    // 遍历找到包含 target 的基本块
    for (auto block : current_function->get_blocks()) {
        auto &insts = const_cast<std::vector<RVInstruction *> &>(block->get_insts());
        auto it = std::find(insts.begin(), insts.end(), target);
        if (it != insts.end()) {
>>>>>>> origin/backend_riscv_1_graph_noSharePtr
            insts.insert(it, new_inst);
            return;
        }
    }
}

<<<<<<< HEAD
void RVRegAllocator::insert_instruction_after(RVInstruction* target,
                                              RVInstruction* new_inst) {
    for (auto *block : current_function->get_blocks()) {
        auto &insts = const_cast<std::vector<RVInstruction*> &>(block->get_insts());
        if (auto it = std::find(insts.begin(), insts.end(), target); it != insts.end()) {
=======
void RVRegAllocator::insert_instruction_after(RVInstruction *target, RVInstruction *new_inst) {
    for (auto block : current_function->get_blocks()) {
        auto &insts = const_cast<std::vector<RVInstruction *> &>(block->get_insts());
        auto it = std::find(insts.begin(), insts.end(), target);
        if (it != insts.end()) {
>>>>>>> origin/backend_riscv_1_graph_noSharePtr
            insts.insert(it + 1, new_inst);
            return;
        }
    }
}

}  // namespace backend::riscv
