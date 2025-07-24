#include "ir/support.hpp"

namespace ir::opt_support {
bool LoopInfo::contains(std::shared_ptr<ir::BasicBlock> block) const {
    if (std::find(blocks.begin(), blocks.end(), block) != blocks.end()) return true;
    for (const auto &child : children) {
        if (child->contains(block)) return true;
    }
    return false;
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
}  // namespace ir::opt_support
