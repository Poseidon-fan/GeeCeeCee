#include <memory>
#include <vector>

#include "ir/mod.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {

static bool check_gep(std::shared_ptr<ir::Getelementptr> gep);
static bool can_fuse(std::shared_ptr<ir::Getelementptr> pre_gep, std::shared_ptr<ir::Getelementptr> gep);
static bool can_value_fuse(std::shared_ptr<ir::Getelementptr> pre_gep, std::shared_ptr<ir::Getelementptr> gep);
static void fuse(std::shared_ptr<ir::Getelementptr> pre_gep, std::shared_ptr<ir::Getelementptr> gep);
static void value_fuse(std::shared_ptr<ir::Getelementptr> pre_gep, std::shared_ptr<ir::Getelementptr> gep);
static void run_gep_fuse(std::shared_ptr<ir::Function> function);
static bool is_safe_to_fuse(std::shared_ptr<ir::Getelementptr> pre_gep, std::shared_ptr<ir::Getelementptr> gep);

bool GepFuse::run(ir::Module *module) {
    logger::INFO("Running GepFuse...");

    for (auto &function : module->get_functions_ref()) {
        if (!function->get_basic_blocks_ref().empty()) {
            run_gep_fuse(function);
        }
    }

    return false;
}

static void run_gep_fuse(std::shared_ptr<ir::Function> function) {
    // 第一阶段：删除 gep target, 0 的无用指令
    for (auto &block : function->get_basic_blocks_ref()) {
        std::vector<std::shared_ptr<ir::Instruction>> to_remove;
        auto instructions = block->get_instructions_ref();

        for (auto &inst : instructions) {
            if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(inst)) {
                if (check_gep(gep)) {
                    // 将所有使用替换为base
                    util::replace_all_uses_with(gep, gep->base_ptr());
                    to_remove.push_back(gep);
                }
            }
        }

        // 删除标记的指令
        for (auto &inst : to_remove) {
            util::remove_instruction(inst);
        }
    }

    // 第二阶段：融合连续的GEP指令 - 严格按照Java逻辑重新遍历每个基本块
    for (auto &block : function->get_basic_blocks_ref()) {
        bool changed = true;
        while (changed) {
            changed = false;
            auto instructions = block->get_instructions_ref();
            std::vector<std::shared_ptr<ir::Instruction>> inst_snapshot(instructions.begin(), instructions.end());

            for (auto &inst : inst_snapshot) {
                if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(inst)) {
                    // 检查这个指令是否还在基本块中（可能已被删除）
                    bool still_exists = false;
                    for (auto &current_inst : block->get_instructions_ref()) {
                        if (current_inst == inst) {
                            still_exists = true;
                            break;
                        }
                    }
                    if (!still_exists) continue;

                    if (auto pre_gep = std::dynamic_pointer_cast<ir::Getelementptr>(gep->base_ptr())) {
                        // 安全性检查：确保两个GEP在同一基本块且支配关系正确
                        if (is_safe_to_fuse(pre_gep, gep)) {
                            if (can_fuse(pre_gep, gep)) {
                                fuse(pre_gep, gep);
                                changed = true;
                                break;  // 重新开始遍历
                            } else if (can_value_fuse(pre_gep, gep)) {
                                value_fuse(pre_gep, gep);
                                changed = true;
                                break;  // 重新开始遍历
                            }
                        }
                    }
                }
            }
        }
    }
}

// 检查是否是形如 gep target, 0 的无用GEP
static bool check_gep(std::shared_ptr<ir::Getelementptr> gep) {
    auto indexes = gep->get_indexes();
    if (indexes.size() != 1) return false;

    if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(indexes[0])) {
        return const_int->get_val() == 0;
    }

    return false;
}

// 检查是否可以完全融合（两个索引都是常量）
static bool can_fuse(std::shared_ptr<ir::Getelementptr> pre_gep, std::shared_ptr<ir::Getelementptr> gep) {
    auto pre_indexes = pre_gep->get_indexes();
    auto now_indexes = gep->get_indexes();

    if (pre_indexes.empty() || now_indexes.empty()) return false;

    auto pre_last_value = pre_indexes.back();
    auto now_first_value = now_indexes[0];

    return std::dynamic_pointer_cast<ir::Constant>(pre_last_value) != nullptr &&
           std::dynamic_pointer_cast<ir::Constant>(now_first_value) != nullptr;
}

// 检查是否可以部分融合（至少一个索引是常量）
static bool can_value_fuse(std::shared_ptr<ir::Getelementptr> pre_gep, std::shared_ptr<ir::Getelementptr> gep) {
    auto pre_indexes = pre_gep->get_indexes();
    auto now_indexes = gep->get_indexes();

    if (pre_indexes.empty() || now_indexes.empty()) return false;

    auto pre_last_value = pre_indexes.back();
    auto now_first_value = now_indexes[0];

    return std::dynamic_pointer_cast<ir::Constant>(pre_last_value) != nullptr ||
           std::dynamic_pointer_cast<ir::Constant>(now_first_value) != nullptr;
}

// 执行完全融合 - 创建新GEP替换旧GEP
static void fuse(std::shared_ptr<ir::Getelementptr> pre_gep, std::shared_ptr<ir::Getelementptr> gep) {
    auto pre_indexes = pre_gep->get_indexes();
    auto now_indexes = gep->get_indexes();

    std::vector<std::shared_ptr<ir::Value>> new_indexes;

    // 添加pre_gep的前n-1个索引
    for (size_t i = 0; i < pre_indexes.size() - 1; i++) {
        new_indexes.push_back(pre_indexes[i]);
    }

    // 合并最后一个索引和第一个索引
    auto pre_const = std::dynamic_pointer_cast<ir::ConstantInt>(pre_indexes.back());
    auto now_const = std::dynamic_pointer_cast<ir::ConstantInt>(now_indexes[0]);

    int merged_value = pre_const->get_val() + now_const->get_val();
    auto merged_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), merged_value);
    new_indexes.push_back(merged_const);

    // 添加当前GEP的剩余索引
    for (size_t i = 1; i < now_indexes.size(); i++) {
        new_indexes.push_back(now_indexes[i]);
    }

    // 创建新的GEP指令替换当前GEP（保持插入位置不变，确保支配关系与类型一致）
    auto block = gep->get_parent_block().lock();
    auto new_gep = ir::Getelementptr::create(block, pre_gep->base_ptr(), new_indexes, gep->get_name());
    block->add_instruction(gep->node, new_gep);
    util::replace_all_uses_with(gep, new_gep);
    util::remove_instruction(gep);

    // 检查pre_gep是否还有其他使用者，如果没有则删除它
    // 注意：由于我们刚刚删除了gep，pre_gep的用户列表应该已经更新
    bool has_other_users = false;
    for (const auto &weak_user : pre_gep->get_users_ref()) {
        if (auto user = weak_user.lock()) {
            has_other_users = true;
            break;
        }
    }
    if (!has_other_users) {
        util::remove_instruction(pre_gep);
    }
}

// 执行部分融合 - 创建新GEP替换旧GEP
static void value_fuse(std::shared_ptr<ir::Getelementptr> pre_gep, std::shared_ptr<ir::Getelementptr> gep) {
    auto pre_indexes = pre_gep->get_indexes();
    auto now_indexes = gep->get_indexes();

    std::vector<std::shared_ptr<ir::Value>> new_indexes;

    // 添加pre_gep的前n-1个索引
    for (size_t i = 0; i < pre_indexes.size() - 1; i++) {
        new_indexes.push_back(pre_indexes[i]);
    }

    auto pre_value = pre_indexes.back();
    auto now_value = now_indexes[0];

    // 根据哪个是常量来决定如何融合
    if (auto now_const = std::dynamic_pointer_cast<ir::ConstantInt>(now_value)) {
        // 当前GEP的第一维是常量
        if (now_const->get_val() == 0) {
            // 如果是0，直接使用pre_value
            new_indexes.push_back(pre_value);
        } else {
            return;  // 不处理非0的情况
        }
    } else if (auto pre_const = std::dynamic_pointer_cast<ir::ConstantInt>(pre_value)) {
        // pre_gep的最后一维是常量
        if (pre_const->get_val() == 0) {
            // 如果是0，直接使用now_value
            new_indexes.push_back(now_value);
        } else {
            return;  // 不处理非0的情况
        }
    } else {
        return;  // 都不是常量，不应该到这里
    }

    // 添加当前GEP的剩余索引
    for (size_t i = 1; i < now_indexes.size(); i++) {
        new_indexes.push_back(now_indexes[i]);
    }

    // 创建新的GEP指令替换当前GEP（保持插入位置不变，确保支配关系与类型一致）
    auto block = gep->get_parent_block().lock();
    auto new_gep = ir::Getelementptr::create(block, pre_gep->base_ptr(), new_indexes, gep->get_name());
    block->add_instruction(gep->node, new_gep);
    util::replace_all_uses_with(gep, new_gep);
    util::remove_instruction(gep);

    // 检查pre_gep是否还有其他使用者，如果没有则删除它
    // 注意：由于我们刚刚删除了gep，pre_gep的用户列表应该已经更新
    bool has_other_users = false;
    for (const auto &weak_user : pre_gep->get_users_ref()) {
        if (auto user = weak_user.lock()) {
            has_other_users = true;
            break;
        }
    }
    if (!has_other_users) {
        util::remove_instruction(pre_gep);
    }
}

// 安全性检查：确保两个GEP在同一基本块且支配关系正确
static bool is_safe_to_fuse(std::shared_ptr<ir::Getelementptr> pre_gep, std::shared_ptr<ir::Getelementptr> gep) {
    // 检查两个GEP是否在同一基本块中
    auto pre_block = pre_gep->get_parent_block().lock();
    auto gep_block = gep->get_parent_block().lock();

    if (!pre_block || !gep_block || pre_block != gep_block) {
        return false;
    }

    // 检查pre_gep是否在gep之前（在同一基本块中的支配关系）
    auto &instructions = gep_block->get_instructions_ref();
    bool found_pre_gep = false;

    for (auto &inst : instructions) {
        if (inst == pre_gep) {
            found_pre_gep = true;
        } else if (inst == gep) {
            return found_pre_gep;  // gep必须在pre_gep之后
        }
    }

    return false;
}

}  // namespace opt::pass
