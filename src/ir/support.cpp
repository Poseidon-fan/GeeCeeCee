#include "ir/support.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "ir/value.hpp"
#include "util.hpp"

namespace ir::opt_support {
static uint64_t encode(uint32_t v1, uint32_t v2) {
    assert(v1 != v2);
    if (v1 < v2) std::swap(v1, v2);
    return (static_cast<uint64_t>(v1) << 32) | v2;
}

void AliasInfo::add_pair(uint32_t attr1, uint32_t attr2) { distinct_pairs.insert(encode(attr1, attr2)); }

void AliasInfo::add_distinct_group(std::unordered_set<uint32_t> group) {
    if (!group.empty()) distinct_groups.push_back(std::move(group));
}

void AliasInfo::add_value(std::shared_ptr<ir::Value> p, std::vector<uint32_t> attrs) {
    pointer_attrs.emplace(p, std::move(attrs));
}

bool AliasInfo::is_distinct(std::shared_ptr<ir::Value> p1, std::shared_ptr<ir::Value> p2) const {
    if (!pointer_attrs.count(p1) || !pointer_attrs.count(p2)) return false;
    if (p1 == p2) return false;
    const auto &attr1 = pointer_attrs.at(p1);
    const auto &attr2 = pointer_attrs.at(p2);
    for (auto attr_x : attr1) {
        for (auto attr_y : attr2) {
            if (attr_x == attr_y) continue;
            if (distinct_pairs.count(encode(attr_x, attr_y))) return true;
            for (const auto &group : distinct_groups) {
                if (group.count(attr_x) && group.count(attr_y)) return true;
            }
        }
    }
    return false;
}

const std::vector<uint32_t> &AliasInfo::inherit_from(std::shared_ptr<ir::Value> ptr) const {
    if (!pointer_attrs.count(ptr)) return empty;
    return pointer_attrs.at(ptr);
}

bool AliasInfo::append_attr(std::shared_ptr<ir::Value> p, const std::vector<uint32_t> &new_attrs) {
    if (new_attrs.empty()) return false;
    assert(pointer_attrs.count(p));
    auto &attrs = pointer_attrs.at(p);
    const auto old_size = attrs.size();
    attrs.insert(attrs.cend(), new_attrs.cbegin(), new_attrs.cend());
    std::sort(attrs.begin(), attrs.end());
    attrs.erase(std::unique(attrs.begin(), attrs.end()), attrs.end());
    return attrs.size() != old_size;
}

bool AliasInfo::append_attr(std::shared_ptr<ir::Value> p, uint32_t new_attr) {
    assert(pointer_attrs.count(p));
    auto &attrs = pointer_attrs.at(p);
    if (std::find(attrs.cbegin(), attrs.cend(), new_attr) == attrs.end()) {
        attrs.push_back(new_attr);
        return true;
    }
    return false;
}

void AliasInfo::clear() {
    distinct_pairs.clear();
    distinct_groups.clear();
    pointer_attrs.clear();
}

const std::unordered_map<std::shared_ptr<ir::Value>, std::vector<uint32_t>> &AliasInfo::get_pointer_attrs() const {
    return pointer_attrs;
}

}  // namespace ir::opt_support

namespace ir::opt_support {
std::optional<int> SCEVExpr::constant() const {
    if (std::holds_alternative<int>(value)) {
        return std::get<int>(value);
    }
    return std::nullopt;
}

std::optional<std::vector<std::shared_ptr<SCEVExpr>>> SCEVExpr::operands() const {
    if (std::holds_alternative<std::vector<std::shared_ptr<SCEVExpr>>>(value)) {
        return std::get<std::vector<std::shared_ptr<SCEVExpr>>>(value);
    }
    return std::nullopt;
}

std::optional<std::reference_wrapper<std::vector<std::shared_ptr<SCEVExpr>>>> SCEVExpr::operands_ref() {
    if (std::holds_alternative<std::vector<std::shared_ptr<SCEVExpr>>>(value)) {
        return std::ref(std::get<std::vector<std::shared_ptr<SCEVExpr>>>(value));
    }
    return std::nullopt;
}

std::optional<std::shared_ptr<SCEVExpr>> SCEVInfo::query(std::shared_ptr<ir::Value> value) {
    if (!expr_map.count(value)) {
        if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(value)) {
            expr_map[value] = std::make_shared<SCEVExpr>(SCEVExpr::SCEVType::CONSTANT, const_int->get_val());
        } else {
            return std::nullopt;
        }
    }
    return expr_map.at(value);
}

std::shared_ptr<SCEVExpr> SCEVExpr::clone() const {
    std::variant<int, std::vector<std::shared_ptr<SCEVExpr>>> cloned_value;
    if (std::holds_alternative<int>(value)) {
        cloned_value = constant().value();
    } else {
        auto ori_operands = operands().value();
        std::vector<std::shared_ptr<SCEVExpr>> cloned_operands;
        cloned_operands.reserve(ori_operands.size());
        for (const auto &operand : ori_operands) {
            cloned_operands.push_back(operand->clone());
        }
        cloned_value = std::move(cloned_operands);
    }
    return std::make_shared<SCEVExpr>(type, std::move(cloned_value), loop.lock());
}

std::ostream &operator<<(std::ostream &os, const SCEVExpr &expr) {
    if (auto constant = expr.constant()) {
        os << "constant " << constant.value();
    } else {
        os << "AddRec{";
        auto operands = expr.operands().value();
        for (size_t i = 0; i < operands.size(); ++i) {
            os << *operands[i];
            if (i < operands.size() - 1) {
                os << " + ";
            }
        }
        os << "}";
    }
    return os;
}

std::ostream &operator<<(std::ostream &os, const SCEVInfo &info) {
    for (const auto &[value, expr] : info.expr_map) {
        os << value->get_name() << " -> " << *expr << std::endl;
    }
    return os;
}

}  // namespace ir::opt_support

namespace ir::opt_support {
bool LoopInfo::contains(std::shared_ptr<ir::BasicBlock> block) const {
    if (std::find(blocks.begin(), blocks.end(), block) != blocks.end()) return true;
    for (const auto &child : children) {
        if (child->contains(block)) return true;
    }
    return false;
}

std::unordered_set<std::shared_ptr<ir::BasicBlock>> LoopInfo::all_blocks() const {
    std::unordered_set<std::shared_ptr<ir::BasicBlock>> blocks;
    blocks.insert(this->blocks.begin(), this->blocks.end());
    for (const auto &child : children) {
        auto child_blocks = child->all_blocks();
        // FIXME: remove this assertion
        for (const auto &child_block : child_blocks) {
            assert(blocks.find(child_block) == blocks.end() && "block in child loop should not be in parent loop");
        }
        blocks.insert(child_blocks.begin(), child_blocks.end());
    }
    return blocks;
}

std::optional<int> LoopInfo::size() const {
    if (!trip_count.has_value()) return std::nullopt;
    int size = 0;
    for (const auto &block : all_blocks()) {
        size += static_cast<int>(block->get_instructions_ref().size());
    }
    return trip_count.value() * size;
}

bool LoopInfo::defined(std::shared_ptr<ir::Value> value) const {
    if (std::dynamic_pointer_cast<ir::Constant>(value)) return false;
    if (std::dynamic_pointer_cast<ir::Argument>(value)) return false;
    assert(std::dynamic_pointer_cast<ir::Instruction>(value));
    return this->contains((std::dynamic_pointer_cast<ir::Instruction>(value))->get_parent_block().lock());
}

void BasicBlockOptInfo::remove_successor(const std::shared_ptr<ir::BasicBlock> &successor) {
    successors.erase(std::remove_if(successors.begin(),
                                    successors.end(),
                                    [&](const std::weak_ptr<BasicBlock> &weak_successor) {
                                        return weak_successor.expired() || weak_successor.lock() == successor;
                                    }),
                     successors.end());
}

void BasicBlockOptInfo::remove_predecessor(const std::shared_ptr<ir::BasicBlock> &predecessor) {
    predecessors.erase(std::remove_if(predecessors.begin(),
                                      predecessors.end(),
                                      [&](const std::weak_ptr<BasicBlock> &weak_predecessor) {
                                          return weak_predecessor.expired() || weak_predecessor.lock() == predecessor;
                                      }),
                       predecessors.end());
}
bool BasicBlockOptInfo::dominates(std::shared_ptr<BasicBlock> block) {
    auto shared_dominated = to_shared_vector(dominated);
    return std::find(shared_dominated.begin(), shared_dominated.end(), block) != shared_dominated.end();
}

std::shared_ptr<LoopCloneInfo> LoopInfo::clone_and_info() const {
    auto info = std::make_shared<LoopCloneInfo>();

    info->src = std::const_pointer_cast<LoopInfo>(shared_from_this());

    info->cpy = std::make_shared<LoopInfo>();

    for (auto &child : children) {
        auto child_info = child->clone_and_info();

        info->cpy->children.push_back(child_info->cpy);

        info->merge(child_info);
    }

    // 参考func_inlining中的clone_func实现，克隆所有基本块
    for (auto &bb : blocks) {
        // 创建新的基本块
        auto new_bb = std::make_shared<ir::BasicBlock>(nullptr, gen_block_name());
        info->reflected_block[bb] = new_bb;

        // 克隆指令
        for (auto &inst : bb->get_instructions_ref()) {
            auto new_inst = inst->clone();
            new_bb->add_instruction(new_bb->get_instructions_ref().end(), new_inst);
            new_inst->set_parent_block(new_bb);
            info->reflected_value[inst] = new_inst;
        }

        // 添加到克隆的循环中
        info->cpy->blocks.push_back(new_bb);
    }

    // 修复克隆后的指令操作数引用
    for (auto &bb : info->cpy->blocks) {
        for (auto &inst : bb->get_instructions_ref()) {
            // 使用util::substitute_operand修复操作数引用
            for (size_t i = 0; i < inst->get_operands_ref().size(); i++) {
                auto &operand = inst->get_operands_ref()[i];
                if (info->reflected_value.count(operand)) {
                    auto new_operand = info->reflected_value[operand];
                    operand->remove_user(inst);
                    inst->get_operands_ref()[i] = new_operand;
                    new_operand->add_user(inst);
                }
                // 特殊处理基本块操作数（主要是分支指令）
                else if (auto block = std::dynamic_pointer_cast<ir::BasicBlock>(operand)) {
                    if (info->reflected_block.count(block)) {
                        auto new_block = info->reflected_block[block];
                        operand->remove_user(inst);
                        inst->get_operands_ref()[i] = new_block;
                        new_block->add_user(inst);
                    }
                }
            }
        }
    }

    if (info->reflected_block.count(header)) {
        info->cpy->header = info->reflected_block[header];
    }

    for (auto &entering : enterings) {
        if (info->reflected_block.count(entering)) {
            info->cpy->enterings.insert(info->reflected_block[entering]);
        } else {
            info->cpy->enterings.insert(entering);
        }
    }

    for (auto &exit : exits) {
        if (info->reflected_block.count(exit)) {
            info->cpy->exits.insert(info->reflected_block[exit]);
        } else {
            info->cpy->exits.insert(exit);
        }
    }

    for (auto &latch : latches) {
        if (info->reflected_block.count(latch)) {
            info->cpy->latches.insert(info->reflected_block[latch]);
        }
    }

    for (auto &exiting : exitings) {
        if (info->reflected_block.count(exiting)) {
            info->cpy->exitings.insert(info->reflected_block[exiting]);
        }
    }

    // 复制其他属性
    info->cpy->pre_header = pre_header;
    info->cpy->depth = depth;
    info->cpy->ind_vars = ind_vars;

    auto cp_loop = info->cpy;

    cp_loop->trip_count = trip_count;

    cp_loop->parent = parent;

    // 注意：C++的LoopInfo结构中没有isRoot字段，跳过

    return info;
}
}  // namespace ir::opt_support
