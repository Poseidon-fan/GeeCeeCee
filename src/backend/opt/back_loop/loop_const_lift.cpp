#include "backend/opt/back_loop/loop_const_lift.hpp"

#include "backend/riscv/rv_reg_info.hpp"
#include "log.hpp"
// #include "backend/opt/memory_opt/unknown_base_ls_opt.hpp"
// #include "backend/opt/gp_pooling/gp_pool.hpp"
#include <algorithm>

namespace backend::opt::back_loop {

int LoopConstLift::temp_cnt = 0;

void LoopConstLift::run(backend::riscv::RVModule *module) {
    // 遍历模块中的所有函数
    const auto &functions = module->get_functions();
    for (const auto &pair : functions) {
        auto *function = pair.second;
        if (function->is_external()) continue;
        // function->liveness_analysis();
        run_on_func(function);
    }
}

void LoopConstLift::run_on_func(backend::riscv::RVFunction *function) {
    // 需要在函数的尺度新建中转块
    for (auto *loop : function->get_loops()) {
        while (true) {
            if (!check_on_loop(function, loop)) break;
        }
    }

    // function->liveness_analysis();

    for (auto *loop : function->get_loops()) {
        run_on_loop(loop);
    }

    // for (auto *block : function->get_blocks()) {
    //     run_on_block_bef_ra(block);
    // }
}

bool LoopConstLift::check_on_loop(backend::riscv::RVFunction *function, RiscLoop *risc_loop) {
    for (auto *block : risc_loop->enterings) {
        auto &insts = block->get_insts();
        if (insts.empty()) continue;

        auto *last_inst = insts.back();
        if (last_inst->get_type() != backend::riscv::RVInstType::J) {
            throw std::runtime_error("wrong type");
        }

        // 检查J指令的目标块是否在循环中
        auto *target_label = last_inst->get_target_label();
        if (!target_label) continue;

        // 通过标签名称找到目标基本块
        backend::riscv::RVBasicBlock *target_block = nullptr;
        for (auto *func_block : function->get_blocks()) {
            if (func_block->get_name() == target_label->name()) {
                target_block = func_block;
                break;
            }
        }

        if (!target_block) continue;

        // 检查目标块是否在循环中
        bool target_in_loop = (risc_loop->blocks.find(target_block) != risc_loop->blocks.end());

        if (!target_in_loop) {
            assert(false);
            // 对于所有entering，如果有不是直接j到这里的，那么就不可以直接进行外提
            // 检查一下B指令
            for (auto *ri : insts) {
                if (ri->is_branch_ins()) {
                    // 获取分支指令的目标标签
                    auto *branch_target_label = ri->get_target_label();

                    // 通过标签名称找到分支目标基本块
                    backend::riscv::RVBasicBlock *branch_target_block = nullptr;
                    for (auto *func_block : function->get_blocks()) {
                        if (func_block->get_name() == branch_target_label->name()) {
                            branch_target_block = func_block;
                            break;
                        }
                    }

                    if (!branch_target_block) continue;

                    // 如果分支目标在循环中，需要新建中转块
                    if (risc_loop->blocks.find(branch_target_block) != risc_loop->blocks.end()) {
                        // 如果满足这个情况，就需要新建一个小的块，然后更换enterings
                        std::string new_block_name = "lft_temp_" + std::to_string(temp_cnt++);
                        auto *new_block = function->new_block(new_block_name);

                        risc_loop->enterings.erase(block);  // 因为会return，这里可以直接修改容器
                        risc_loop->enterings.insert(new_block);

                        // 创建新的J指令，跳转到分支目标块
                        auto *new_j = backend::riscv::RVJ::create(branch_target_label);
                        new_block->add_inst(new_j);

                        // 更新前驱后继关系
                        new_block->add_pred(block);
                        block->add_succ(new_block);
                        new_block->add_succ(branch_target_block);
                        branch_target_block->add_pred(new_block);

                        // 更新分支指令的目标为新的中转块
                        ri->replace_target_label(new_block->get_label());

                        return true;
                    }
                }
            }
        }
    }
    return false;
}

void LoopConstLift::run_on_loop(RiscLoop *risc_loop) {
    std::vector<backend::riscv::RVInstruction *> array_list;
    backend::riscv::RVReg *pool_container = nullptr;

    for (auto *block : risc_loop->blocks) {
        for (auto *ri : block->get_insts()) {
            // logger::INFO(block->get_name(), ": ", ri->to_string());
            if (LIFT_FLW_POOL) {
                if (ri->get_type() == backend::riscv::RVInstType::LA ||
                    ri->get_type() == backend::riscv::RVInstType::LI ||
                    (ri->get_type() == backend::riscv::RVInstType::FLW && ri->get_memory_base() == pool_container)) {
                    array_list.push_back(ri);

                    if (ri->get_type() == backend::riscv::RVInstType::LA) {
                        // 检查是否为全局浮点池
                        // 这里需要检查LA指令的内容是否为GPpool，暂时简化处理
                        if (pool_container == nullptr) {
                            pool_container = ri->get_def();
                        } else {
                            // 合并寄存器，这里需要实现merge_reg功能
                            // pool_container->merge_reg(ri->get_def());
                        }
                    }
                }
            } else {
                if (ri->get_type() == backend::riscv::RVInstType::LA) {
                    // logger::INFO(ri->to_string());
                    array_list.push_back(ri);
                } else if (ri->get_type() == backend::riscv::RVInstType::LI) {
                    // 检查LI指令的立即数是否为0，如果是0则不加入集合
                    const auto &operands = ri->get_operands();
                    auto *imm_operand = operands[1];
                    if (auto *imm = dynamic_cast<backend::riscv::RVImmediate *>(imm_operand)) {
                        if (imm->value() != 0) {
                            // logger::INFO(ri->to_string());
                            array_list.push_back(ri);
                        }
                    }
                }
            }
        }
    }

    // 是否存在J指向的不是这个循环的情况
    for (auto *block : risc_loop->enterings) {
        auto &insts = block->get_insts();
        if (insts.empty()) continue;

        auto *last_inst = insts.back();
        if (last_inst->get_type() != backend::riscv::RVInstType::J) {
            throw std::runtime_error("wrong type");
        }

        for (auto *ri : array_list) {
            // 在J指令前插入指令
            auto *cloned_inst = ri->clone();
            // 使用正确的方法插入指令
            last_inst->insert_inst_before_self(cloned_inst);
        }
    }

    // 删除原指令
    for (auto *ri : array_list) {
        ri->delete_self();
    }

    // 递归处理子循环
    for (auto *sub_loop : risc_loop->sub_loops) {
        run_on_loop(sub_loop);
    }
}

void LoopConstLift::run_on_block_bef_ra(backend::riscv::RVBasicBlock *block) {
    std::vector<backend::riscv::RVInstruction *> ls2move;

    for (auto *instr : block->get_insts()) {
        if (instr->is_memory_ins() && instr->get_memory_base() != riscv::reg_info::get_sp()) {
            assert(false);

            auto *base = instr->get_memory_base();
            long off = instr->get_memory_offset();  // 需要从指令中获取偏移量

            if (instr->is_load_ins()) {
                auto list =
                    backend::opt::memory_opt::UnknownBaseLSOpt::query_by_off(instr->get_memory_val(), base, off);

                backend::opt::memory_opt::UnknownBaseLSOpt::remove_by_reg(instr->get_memory_val());
                backend::opt::memory_opt::UnknownBaseLSOpt::remove_by_base(instr->get_memory_val());

                if (!list.empty()) {
                    ls2move.push_back(instr);
                    if (list[0].get_reg() != instr->get_memory_val()) {
                        // 合并寄存器，这里需要实现merge_reg功能
                        // list[0].get_reg()->merge_reg(instr->get_memory_val());
                    }
                } else {
                    backend::opt::memory_opt::UnknownBaseLSOpt::records.push_back(
                        backend::opt::memory_opt::UnknownBaseLSOpt::UBRecord(instr->get_memory_val(), off, base));
                }
            } else {
                // 写个简单版的，直接全清空就没事了
                backend::opt::memory_opt::UnknownBaseLSOpt::records.clear();
            }
        } else if (instr->is_jump_ins()) {
            backend::opt::memory_opt::UnknownBaseLSOpt::records.clear();
        } else {
            assert(false);
            // 检查指令的定义寄存器
            auto *def_reg = instr->get_def();
            if (def_reg) {
                backend::opt::memory_opt::UnknownBaseLSOpt::remove_by_reg(def_reg);
                backend::opt::memory_opt::UnknownBaseLSOpt::remove_by_base(def_reg);
            }
        }
    }

    // 删除需要移动的指令
    for (auto *ls : ls2move) {
        ls->delete_self();
    }
}

}  // namespace backend::opt::back_loop
