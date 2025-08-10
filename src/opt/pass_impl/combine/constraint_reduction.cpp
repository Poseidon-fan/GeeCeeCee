#include <cstddef>
#include <cstdint>
#include <memory>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "ir/instruction.hpp"
#include "ir/support.hpp"
#include "ir/type.hpp"
#include "ir/value.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {

struct VarPair {
    std::shared_ptr<ir::Value> v1, v2;
    VarPair(std::shared_ptr<ir::Value> v1, std::shared_ptr<ir::Value> v2) : v1(v1), v2(v2) { assert(v1 < v2); }
    bool operator==(const VarPair &other) const { return v1 == other.v1 && v2 == other.v2; }
};

struct VarPairHasher {
    size_t operator()(const VarPair &vp) const {
        return std::hash<std::shared_ptr<ir::Value>>()(vp.v1) ^ std::hash<std::shared_ptr<ir::Value>>()(vp.v2);
    }
};

enum class KnownRelation { UNKNOWN, TRUE, FALSE };

struct KnownRelations {
    KnownRelation equal = KnownRelation::UNKNOWN;
    KnownRelation less = KnownRelation::UNKNOWN;
    KnownRelation greater = KnownRelation::UNKNOWN;

    bool operator==(const KnownRelations &rhs) const {
        return equal == rhs.equal && less == rhs.less && greater == rhs.greater;
    }

    bool update(const KnownRelations &other) {
        auto old = *this;
        if (other.equal != KnownRelation::UNKNOWN && equal != other.equal) equal = other.equal;
        if (other.less != KnownRelation::UNKNOWN && less != other.less) less = other.less;
        if (other.greater != KnownRelation::UNKNOWN && greater != other.greater) greater = other.greater;
        return !(old == *this);
    }

    void merge(const KnownRelations &other) {
        if (equal != other.equal) equal = KnownRelation::UNKNOWN;
        if (less != other.less) less = KnownRelation::UNKNOWN;
        if (greater != other.greater) greater = KnownRelation::UNKNOWN;
    }

    bool infer() {
        auto old = *this;
        if (equal == KnownRelation::TRUE) {
            less = KnownRelation::FALSE;
            greater = KnownRelation::FALSE;
        }
        if (less == KnownRelation::TRUE) {
            equal = KnownRelation::FALSE;
            greater = KnownRelation::FALSE;
        }
        if (greater == KnownRelation::TRUE) {
            equal = KnownRelation::FALSE;
            less = KnownRelation::FALSE;
        }
        if (less == KnownRelation::FALSE && greater == KnownRelation::FALSE) equal = KnownRelation::TRUE;
        if (equal == KnownRelation::FALSE && less == KnownRelation::FALSE) greater = KnownRelation::TRUE;
        if (equal == KnownRelation::FALSE && greater == KnownRelation::FALSE) less = KnownRelation::TRUE;
        if (less == KnownRelation::FALSE && greater == KnownRelation::FALSE) equal = KnownRelation::TRUE;
        return !(old == *this);
    }
};

using CondSet = std::unordered_map<VarPair, KnownRelations, VarPairHasher>;

static bool modified = false;
static ir::opt_support::IntegerRangeInfo *int_range_info;
std::unordered_map<
    std::shared_ptr<ir::BasicBlock>,
    std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::unordered_map<std::shared_ptr<ir::Value>, bool>>>
    edges;
std::unordered_map<std::shared_ptr<ir::BasicBlock>, std::unordered_map<std::shared_ptr<ir::BasicBlock>, CondSet>>
    edge_sets;
std::unordered_map<std::shared_ptr<ir::BasicBlock>, CondSet> conditions;

static void collect_facts(std::shared_ptr<ir::Function> func);
static void spread_facts(std::shared_ptr<ir::Function> func);

bool ConstraintReduction::run(ir::Module *module) {
    logger::INFO("Running ConstraintReduction...");
    modified = false;
    int_range_info = &module->opt_info.int_range_info;

    module->for_each_func([](auto &func) {
        collect_facts(func);
        spread_facts(func);
        edges.clear();
        edge_sets.clear();
        conditions.clear();
    });

    return modified;
}

static bool add_to_set(CondSet &set,
                       std::shared_ptr<ir::Value> lhs,
                       std::shared_ptr<ir::Value> rhs,
                       KnownRelations relations) {
    if (lhs == rhs) return false;
    if (lhs < rhs) {
        std::swap(lhs, rhs);
        std::swap(relations.less, relations.greater);
    }
    auto &ref = set[VarPair{lhs, rhs}];
    bool m1 = ref.update(relations), m2 = ref.infer();
    return m1 | m2;
}

static std::shared_ptr<ir::ConstantInt> get_imm(int v) {
    static std::unordered_map<int, std::shared_ptr<ir::ConstantInt>> pool;
    if (auto it = pool.find(v); it != pool.end()) return it->second;
    return pool[v] = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), v);
}

static inline std::shared_ptr<ir::ConstantInt> get_imm(int64_t v) { return get_imm(static_cast<int>(v)); }

static void add_edge(std::unordered_map<std::shared_ptr<ir::Value>, bool> &edges,
                     std::shared_ptr<ir::Value> cond,
                     bool val) {
    if (!edges.emplace(cond, val).second) return;

    if (val) {
        auto and_inst = std::dynamic_pointer_cast<ir::And>(cond);
        if (!and_inst) return;
        auto v1 = and_inst->get_operands_ref()[0], v2 = and_inst->get_operands_ref()[1];
        add_edge(edges, v1, true);
        if (v1 != v2) add_edge(edges, v2, true);
    } else {
        auto or_inst = std::dynamic_pointer_cast<ir::Or>(cond);
        if (!or_inst) return;
        auto v1 = or_inst->get_operands_ref()[0], v2 = or_inst->get_operands_ref()[1];
        add_edge(edges, v1, false);
        add_edge(edges, v2, false);
    }
}

static void collect_facts(std::shared_ptr<ir::Function> func) {
    constexpr const uint32_t max_additional_facts = 32;
    uint32_t additional_fact = 0;
    for (const auto &block : func->get_basic_blocks_ref()) {
        auto &cond_set = conditions[block];
        for (const auto &inst : block->get_instructions_ref()) {
            if (inst->get_type() == ir::IntegerType::get(32) && additional_fact < max_additional_facts) {
                const auto r = int_range_info->query(inst, inst, 5);

                if (r.min() != std::numeric_limits<int32_t>::min()) {
                    if (++additional_fact <= max_additional_facts)
                        add_to_set(
                            cond_set,
                            inst,
                            get_imm(r.min()),
                            KnownRelations{KnownRelation::UNKNOWN, KnownRelation::FALSE, KnownRelation::UNKNOWN});
                }
                if (r.max() != std::numeric_limits<int32_t>::max()) {
                    if (++additional_fact <= max_additional_facts)
                        add_to_set(
                            cond_set,
                            inst,
                            get_imm(r.max()),
                            KnownRelations{KnownRelation::UNKNOWN, KnownRelation::UNKNOWN, KnownRelation::FALSE});
                }
            }

            if (auto br = std::dynamic_pointer_cast<ir::Br>(inst); br && br->is_cond_branch()) {
                const auto cond = br->get_operands_ref()[0];
                if (std::dynamic_pointer_cast<ir::ConstantInt>(cond)) continue;

                const auto true_target = std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref()[1]);
                const auto false_target = std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref()[2]);
                if (true_target == false_target) continue;

                add_edge(edges[true_target][block], cond, true);
                add_edge(edges[false_target][block], cond, false);
            }
        }
    }
}

static void spread_facts(std::shared_ptr<ir::Function> func) {
    const auto true_val = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), 1);
    const auto false_val = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), 0);
    std::queue<std::shared_ptr<ir::BasicBlock>> worklist;
    std::unordered_set<std::shared_ptr<ir::BasicBlock>> in_queue;
    std::unordered_map<std::shared_ptr<ir::BasicBlock>, uint32_t> enqueue_cnt;
    constexpr const uint32_t max_enqueue_cnt = 60;

    auto update_edge_set = [&](const CondSet &src, CondSet &dst) {
        bool changed = false;
        for (const auto &[pair, rel] : src) {
            changed |= add_to_set(dst, pair.v1, pair.v2, rel);
        }
        return changed;
    };

    auto update_block = [&](std::shared_ptr<ir::BasicBlock> block) {
        auto &src = conditions[block];
        if (src.empty()) return;
        for (const auto &weak_succ : block->opt_info.successors) {
            auto succ = weak_succ.lock();
            if (update_edge_set(src, edge_sets[succ][block]) && in_queue.insert(succ).second &&
                ++enqueue_cnt[succ] < max_enqueue_cnt)
                worklist.push(succ);
        }
    };

    // 1. convert to edge_sets
    for (auto &block : func->get_basic_blocks_ref()) {
        auto &edge_set = edge_sets[block];
        for (auto &[src, edge] : edges[block]) {
            auto &set = edge_set[src];
            for (auto &[cond, val] : edge) {
                add_to_set(
                    set,
                    cond,
                    true_val,
                    {val ? KnownRelation::TRUE : KnownRelation::FALSE, KnownRelation::UNKNOWN, KnownRelation::UNKNOWN});
                auto icmp = std::dynamic_pointer_cast<ir::ICmp>(cond);
                if (!cond) continue;
                auto v1 = icmp->get_operands_ref()[0], v2 = icmp->get_operands_ref()[1];
                auto op = val ? icmp->get_cmp_type() : ~icmp->get_cmp_type();
                switch (op) {
                    case ir::ICmp::ICmpType::EQ:
                        add_to_set(set, v1, v2, {KnownRelation::TRUE, KnownRelation::FALSE, KnownRelation::FALSE});
                        break;
                    case ir::ICmp::ICmpType::NE:
                        add_to_set(set, v1, v2, {KnownRelation::FALSE, KnownRelation::UNKNOWN, KnownRelation::UNKNOWN});
                        break;
                    case ir::ICmp::ICmpType::SLT:
                        add_to_set(set, v1, v2, {KnownRelation::FALSE, KnownRelation::TRUE, KnownRelation::FALSE});
                        break;
                    case ir::ICmp::ICmpType::SLE:
                        add_to_set(set, v1, v2, {KnownRelation::UNKNOWN, KnownRelation::UNKNOWN, KnownRelation::FALSE});
                        break;
                    case ir::ICmp::ICmpType::SGT:
                        add_to_set(set, v1, v2, {KnownRelation::FALSE, KnownRelation::FALSE, KnownRelation::TRUE});
                        break;
                    case ir::ICmp::ICmpType::SGE:
                        add_to_set(set, v1, v2, {KnownRelation::UNKNOWN, KnownRelation::FALSE, KnownRelation::UNKNOWN});
                        break;
                    default:
                        break;
                }
            }

            if (in_queue.insert(block).second) worklist.push(block);
            update_block(block);
        }
    }

    // 2. combine and infer to conditions
    while (!worklist.empty()) {
        const auto u = worklist.front();
        in_queue.erase(u);
        worklist.pop();

        auto preds = to_shared_vector(u->opt_info.predecessors);
        auto &dst = conditions[u];
        if (preds.size() == 1 && preds.front() != u) {
            bool changed = false;
            for (auto &[pair, rel] : edge_sets[u][preds.front()]) {
                changed |= add_to_set(dst, pair.v1, pair.v2, rel);
            }
            // changed |=
        }
    }
}

}  // namespace opt::pass
