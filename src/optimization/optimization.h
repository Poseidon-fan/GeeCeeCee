#ifndef OPTIMIZATION_H
#define OPTIMIZATION_H
#include <memory>
#include <unordered_set>

#include "ir/module.hpp"

namespace optimization {
class Pass;

class Pass {
public:
    explicit Pass() = default;
    virtual ~Pass() = default;
    virtual void run(ir::Module *module) const = 0;
};

class RemoveUnreachableInstructions : public Pass {
public:
    explicit RemoveUnreachableInstructions() = default;
    void run(ir::Module *module) const override;
};

class ControlFlowGraphAnalyzation : public Pass {
public:
    explicit ControlFlowGraphAnalyzation() = default;
    void run(ir::Module *module) const override;
};

class RemoveUnreachableBasicBlocks : public Pass {
public:
    explicit RemoveUnreachableBasicBlocks() = default;
    void run(ir::Module *module) const override;

private:
    static void check_reachable(const std::shared_ptr<ir::BasicBlock> &basic_block,
                                std::unordered_map<std::shared_ptr<ir::BasicBlock>, bool> &reachable_map);
};

class DominanceAnalyzation : public Pass {
public:
    explicit DominanceAnalyzation() = default;
    void run(ir::Module *module) const override;

private:
    static void build_dominance(std::shared_ptr<ir::Function> func);
    static void build_immediate_dominance(std::shared_ptr<ir::Function> func);
    static void build_dominance_frontier(std::shared_ptr<ir::Function> func);
    static void build_reachable(std::vector<std::shared_ptr<ir::BasicBlock>> &reachable,
                                const std::shared_ptr<ir::BasicBlock> &root,
                                const std::shared_ptr<ir::BasicBlock> &dominator);
};

class Mem2Reg : public Pass {
public:
    explicit Mem2Reg() = default;
    void run(ir::Module *module) const override;
};
}  // namespace optimization

#endif  // OPTIMIZATION_H
