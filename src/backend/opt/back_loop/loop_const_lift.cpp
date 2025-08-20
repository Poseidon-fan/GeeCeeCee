#include "backend/opt/back_loop/loop_const_lift.hpp"

#include <set>
#include <vector>

#include "backend/riscv/rv_reg_info.hpp"
#include "log.hpp"

namespace backend::opt::back_loop {

int LoopConstLift::temp_cnt = 0;

void LoopConstLift::run(backend::riscv::RVModule *module) {
    // 遍历模块中的所有函数
    const auto &functions = module->get_functions();
    for (const auto &pair : functions) {
        auto *function = pair.second;
        if (function->is_external()) continue;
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

    for (auto *loop : function->get_loops()) {
        run_on_loop(function, loop);
    }
}

bool LoopConstLift::check_on_loop(backend::riscv::RVFunction *function, RiscLoop *risc_loop) {
    for (auto *block : risc_loop->enterings) {
        auto &insts = block->get_insts();
        if (insts.empty()) continue;

        auto *last_inst = insts.back();
        if (last_inst->get_type() != backend::riscv::RVInstType::J) {
            assert(false);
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
            // assert(false);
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

                        risc_loop->enterings.erase(block);  // 因为会return，这里可以直接修改容器
                        risc_loop->enterings.insert(new_block);

                        return true;
                    }
                }
            }
        }
    }
    return false;
}

void LoopConstLift::run_on_loop(backend::riscv::RVFunction *function, RiscLoop *risc_loop) {
    std::set<backend::riscv::RVInstruction *> array_list;

    for (auto *block : risc_loop->blocks) {
        for (auto *ri : block->get_insts()) {
            // logger::INFO(block->get_name(), ": ", ri->to_string());
            if (ri->get_type() == backend::riscv::RVInstType::LA) {
                // logger::INFO(ri->to_string());
                array_list.insert(ri);
            } else if (ri->get_type() == backend::riscv::RVInstType::LI) {
                // 检查LI指令的立即数是否为0，如果是0则不加入集合
                const auto &operands = ri->get_operands();
                auto *imm_operand = operands[1];
                if (auto *imm = dynamic_cast<backend::riscv::RVImmediate *>(imm_operand)) {
                    if (imm->value() != 0) {
                        // logger::INFO(ri->to_string());
                        array_list.insert(ri);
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
            assert(false);
        }

        // 先收集所有需要替换的指令和对应的MV指令
        std::vector<std::pair<backend::riscv::RVInstruction *, backend::riscv::RVInstruction *>> replacements;

        for (auto *ri : array_list) {
            // 安全检查
            if (!ri || !ri->get_def()) continue;

            // 分配一个新的虚拟寄存器来加载
            auto *new_reg = backend::riscv::RVVirReg::create(
                function->get_next_vreg_index(), backend::riscv::RVVirReg::RegType::INT_TYPE, function);

            // 克隆指令并设置目标寄存器为新寄存器
            auto *cloned_inst = ri->clone();
            cloned_inst->replace_def(new_reg);

            // 在J指令前插入加载指令
            last_inst->insert_inst_before_self(cloned_inst);

            // 创建MV指令，将新寄存器的值移动到原寄存器
            auto *mv_inst = backend::riscv::RVMv::create(ri->get_def(), new_reg);

            // 收集替换对，稍后统一处理
            replacements.push_back({ri, mv_inst});
        }

        // 在遍历结束后统一替换指令
        for (auto &[old_inst, new_inst] : replacements) {
            if (old_inst && new_inst) {
                old_inst->replace_self(new_inst);
            }
        }
    }

    // 递归处理子循环
    for (auto *sub_loop : risc_loop->sub_loops) {
        run_on_loop(function, sub_loop);
    }
}
}  // namespace backend::opt::back_loop
