#include "ir/mod.hpp"
#include "log.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"

namespace opt::pass {

// 静态辅助函数，完全参考CMMC实现
static bool is_indexed_by_constant_indices(const std::shared_ptr<ir::Alloca> &alloca,
                                           const std::shared_ptr<ir::Type> &type,
                                           int bound);
static bool is_gep_used_inbound_single(const std::shared_ptr<ir::Getelementptr> &gep);
static void scalarize_aggregate(const std::shared_ptr<ir::Alloca> &alloca,
                                const std::shared_ptr<ir::Type> &type,
                                const std::shared_ptr<ir::BasicBlock> &parent_block);

bool SROA::run(ir::Module *module) {
    logger::INFO("Running SROA...");
    bool modified = false;

    module->for_each_func([&](const auto &func) {
        if (func->get_basic_blocks_ref().empty()) return;

        auto entry_block = func->get_basic_blocks_ref().front();
        std::vector<std::shared_ptr<ir::Alloca>> candidates;

        // 收集候选的alloca（仅在entry block，参考CMMC实现）
        entry_block->for_each_instruction([&](const auto &inst) {
            if (auto alloca = std::dynamic_pointer_cast<ir::Alloca>(inst)) {
                auto content_type = alloca->get_content_type();

                // 只处理数组类型
                if (content_type->is_array_ty()) {
                    auto array_type = std::dynamic_pointer_cast<ir::ArrayType>(content_type);
                    int array_size = array_type->get_size();

                    // 数组大小限制：不超过16
                    if (array_size > 16) return;

                    // 检查是否被Phi使用
                    bool used_by_phi = false;
                    for (const auto &weak_user : alloca->get_users_ref()) {
                        if (auto user = weak_user.lock()) {
                            if (auto phi = std::dynamic_pointer_cast<ir::Phi>(user)) {
                                used_by_phi = true;
                                break;
                            }
                        }
                    }
                    if (used_by_phi) return;

                    // 检查是否所有索引都是常量
                    if (is_indexed_by_constant_indices(alloca, content_type, array_size)) {
                        candidates.push_back(alloca);
                    }
                }
            }
        });

        // 对每个候选进行标量替换
        for (const auto &alloca : candidates) {
            auto content_type = alloca->get_content_type();
            auto parent_block = alloca->get_parent_block().lock();
            if (parent_block) {
                scalarize_aggregate(alloca, content_type, parent_block);
                modified = true;
            }
        }
    });

    return modified;
}

// 检查是否所有索引都是常量（参考CMMC的isIndexedByConstantIndices）
static bool is_indexed_by_constant_indices(const std::shared_ptr<ir::Alloca> &alloca,
                                           const std::shared_ptr<ir::Type> &type,
                                           int bound) {
    // 特殊情况：单元素数组，总是可以处理
    if (auto array_type = std::dynamic_pointer_cast<ir::ArrayType>(type)) {
        if (array_type->get_size() == 1) {
            return true;
        }
    }

    // 检查所有用户必须是GEP且索引都是常量
    for (const auto &weak_user : alloca->get_users_ref()) {
        auto user = weak_user.lock();
        if (!user) continue;

        if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(user)) {
            auto indexes = gep->get_indexes();
            if (indexes.size() < 2) return false;

            // 第一个索引必须是0
            auto first_index = std::dynamic_pointer_cast<ir::ConstantInt>(indexes[0]);
            if (!first_index || first_index->get_val() != 0) {
                return false;
            }

            // 第二个索引必须是常量
            auto second_index = std::dynamic_pointer_cast<ir::ConstantInt>(indexes[1]);
            if (!second_index) {
                return false;  // 关键：非常量索引直接拒绝
            }

            // 检查索引范围
            int idx = second_index->get_val();
            if (idx < 0 || idx >= bound) {
                return false;
            }

            // 检查GEP的使用是否安全
            if (!is_gep_used_inbound_single(gep)) {
                return false;
            }
        } else {
            return false;  // 非GEP用户直接拒绝
        }
    }

    return true;
}

// 检查单个GEP是否只被load/store使用
static bool is_gep_used_inbound_single(const std::shared_ptr<ir::Getelementptr> &gep) {
    for (const auto &weak_user : gep->get_users_ref()) {
        auto user = weak_user.lock();
        if (!user) continue;

        auto inst = std::dynamic_pointer_cast<ir::Instruction>(user);
        if (!inst) return false;

        auto inst_type = inst->get_ins_type();
        if (inst_type != ir::Instruction::InstructionType::LOAD &&
            inst_type != ir::Instruction::InstructionType::STORE) {
            return false;
        }
    }
    return true;
}

// 标量化聚合类型（参考CMMC实现）
static void scalarize_aggregate(const std::shared_ptr<ir::Alloca> &alloca,
                                const std::shared_ptr<ir::Type> &type,
                                const std::shared_ptr<ir::BasicBlock> &parent_block) {
    if (auto array_type = std::dynamic_pointer_cast<ir::ArrayType>(type)) {
        int array_size = array_type->get_size();
        auto element_type = array_type->get_element_type();

        // 创建替换的标量alloca
        std::vector<std::shared_ptr<ir::Alloca>> scalar_allocas;
        for (int i = 0; i < array_size; i++) {
            auto scalar_alloca =
                ir::Alloca::create(parent_block, element_type, alloca->get_name() + "_" + std::to_string(i));
            scalar_allocas.push_back(scalar_alloca);

            // 在原alloca之前插入新的alloca
            parent_block->add_instruction(alloca->node, scalar_alloca);
        }

        // 收集所有GEP用户
        std::vector<std::shared_ptr<ir::Getelementptr>> geps_to_replace;
        for (const auto &weak_user : alloca->get_users_ref()) {
            if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(weak_user.lock())) {
                geps_to_replace.push_back(gep);
            }
        }

        // 替换所有GEP（这里只处理常量索引，因为前面已经验证过）
        for (const auto &gep : geps_to_replace) {
            auto indexes = gep->get_indexes();
            if (indexes.size() >= 2) {
                auto second_index = std::dynamic_pointer_cast<ir::ConstantInt>(indexes[1]);
                if (second_index) {
                    int idx = second_index->get_val();
                    if (idx >= 0 && idx < array_size) {
                        // 用对应的标量alloca替换GEP
                        util::replace_all_uses_with(gep, scalar_allocas[idx]);
                        util::remove_instruction(gep);
                    }
                }
            }
        }

        // 移除原来的alloca
        util::remove_instruction(alloca);
    }
}

}  // namespace opt::pass
