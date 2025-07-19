#ifndef GEECEECEE_IR_SUPPORT_HPP
#define GEECEECEE_IR_SUPPORT_HPP

// This file contains the support structures for the optimization passes.

#include <algorithm>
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
