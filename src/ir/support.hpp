#ifndef GEECEECEE_IR_SUPPORT_HPP
#define GEECEECEE_IR_SUPPORT_HPP

// This file contains the support structures for the optimization passes.

#include <algorithm>
#include <iostream>
#include <memory>
#include <optional>
#include <unordered_set>
#include <vector>

#include "util.hpp"

namespace ir {
class Value;
class Function;
class BasicBlock;
}  // namespace ir

namespace ir::opt_support {
struct LoopInfo {
    // The unique Basic Block that dominates all Basic Blocks in the Loop. This Basic Block is called Header
    std::shared_ptr<ir::BasicBlock> header;
    // Basic Blocks that have Header as their successor, i.e., blocks that jump to the loop header
    std::unordered_set<std::shared_ptr<ir::BasicBlock>> latches;
    // The first Basic Block reached after exiting the loop
    std::unordered_set<std::shared_ptr<ir::BasicBlock>> exits;
    // Blocks that are about to exit the loop, i.e., Exiting blocks can jump to Exit blocks
    std::unordered_set<std::shared_ptr<ir::BasicBlock>> exitings;
    // All Basic Blocks contained in the loop
    std::vector<std::shared_ptr<ir::BasicBlock>> blocks;
    // extry blocks that can jump to the loop header
    std::unordered_set<std::shared_ptr<ir::BasicBlock>> enterings;
    // if the loop has only one entring, it's the pre-header
    std::shared_ptr<ir::BasicBlock> pre_header;
    // Sub-loops
    std::vector<std::shared_ptr<LoopInfo>> children;
    // Parent loop
    std::weak_ptr<LoopInfo> parent;
    // Depth of the loop
    int depth;

    // recursive judge if given block is in the loop
    bool contains(std::shared_ptr<ir::BasicBlock> block) const {
        if (std::find(blocks.begin(), blocks.end(), block) != blocks.end()) return true;
        for (const auto &child : children) {
            if (child->contains(block)) return true;
        }
        return false;
    }
};
class LoopForest {
    std::vector<std::shared_ptr<LoopInfo>> top_loops;

public:
    void clear() { top_loops.clear(); }
    void add_top_loop(std::shared_ptr<LoopInfo> loop) { top_loops.push_back(loop); }

    class LoopIterator {
    private:
        std::vector<std::shared_ptr<LoopInfo>> stack;
        std::unordered_set<std::shared_ptr<LoopInfo>> visited;

    public:
        LoopIterator() = default;

        explicit LoopIterator(const std::vector<std::shared_ptr<LoopInfo>> &top_loops) {
            for (auto it = top_loops.rbegin(); it != top_loops.rend(); ++it) {
                stack.push_back(*it);
            }
        }
        std::shared_ptr<LoopInfo> operator*() const {
            if (stack.empty()) {
                return nullptr;
            }
            return stack.back();
        }
        std::shared_ptr<LoopInfo> operator->() const { return operator*(); }
        LoopIterator &operator++() {
            if (stack.empty()) {
                return *this;
            }
            auto current = stack.back();
            stack.pop_back();
            if (visited.find(current) == visited.end()) {
                visited.insert(current);
                for (auto it = current->children.rbegin(); it != current->children.rend(); ++it) {
                    stack.push_back(*it);
                }
            }
            return *this;
        }
        LoopIterator operator++(int) {
            LoopIterator temp = *this;
            ++(*this);
            return temp;
        }
        bool operator==(const LoopIterator &other) const { return stack.empty() && other.stack.empty(); }
        bool operator!=(const LoopIterator &other) const { return !(*this == other); }
    };
    LoopIterator begin() const { return LoopIterator(top_loops); }
    LoopIterator end() const { return LoopIterator(); }
    size_t size() const { return top_loops.size(); }
    bool empty() const { return top_loops.empty(); }
};
}  // namespace ir::opt_support

namespace ir::opt_support {
struct FunctionOptInfo {
    ir::Function *parent_func;

    // marked by PureFunctionAnalysis
    bool is_pure = false;
    // marked by PureFunctionAnalysis, the global vars that this function affects
    std::unordered_set<std::shared_ptr<ir::Value>> effected_global_vars{};
    // marked by SideEffectAnalyzation
    bool has_side_effect = true;
    // the functions that this function calls
    std::unordered_set<std::shared_ptr<ir::Function>> callees{};
    // the functions that call this function
    std::unordered_set<std::shared_ptr<ir::Function>> callers{};
    // marked by CallGraphAnalysis
    bool is_recursive = false;
    // loop forest contains all top-level loops
    LoopForest loop_forest{};
};

struct BasicBlockOptInfo {
    ir::BasicBlock *parent_block;

    // control flow graph
    std::vector<std::weak_ptr<BasicBlock>> successors{};
    std::vector<std::weak_ptr<BasicBlock>> predecessors{};

    // dominance
    std::vector<std::weak_ptr<BasicBlock>> dominated{};
    std::weak_ptr<BasicBlock> immediate_dominator{};
    std::vector<std::weak_ptr<BasicBlock>> immediate_dominated{};
    std::optional<int> dominance_depth{};
    std::vector<std::weak_ptr<BasicBlock>> dominance_frontier{};

    // loop
    std::weak_ptr<LoopInfo> loop{};
    bool is_loop_header = false;

    void remove_successor(const std::shared_ptr<ir::BasicBlock> &successor) {
        successors.erase(std::remove_if(successors.begin(),
                                        successors.end(),
                                        [&](const std::weak_ptr<BasicBlock> &weak_successor) {
                                            return weak_successor.expired() || weak_successor.lock() == successor;
                                        }),
                         successors.end());
    }

    void remove_predecessor(const std::shared_ptr<ir::BasicBlock> &predecessor) {
        predecessors.erase(std::remove_if(predecessors.begin(),
                                          predecessors.end(),
                                          [&](const std::weak_ptr<BasicBlock> &weak_predecessor) {
                                              return weak_predecessor.expired() ||
                                                     weak_predecessor.lock() == predecessor;
                                          }),
                           predecessors.end());
    }
    bool dominates(std::shared_ptr<BasicBlock> block) {
        auto shared_dominated = to_shared_vector(dominated);
        return std::find(shared_dominated.begin(), shared_dominated.end(), block) != shared_dominated.end();
    }
};

}  // namespace ir::opt_support

#endif  // GEECEECEE_IR_SUPPORT_HPP
