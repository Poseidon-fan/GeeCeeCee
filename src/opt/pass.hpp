#ifndef GEECEECEE_OPT_PASS_HPP
#define GEECEECEE_OPT_PASS_HPP
#include <memory>

#include "ir/module.hpp"

namespace opt::pass {
class Pass;

class Pass {
public:
    virtual ~Pass() = default;
    virtual void run(ir::Module *module) const = 0;
};

#define COMMON_PASS(ClassName)                       \
    class ClassName : public Pass {                  \
    public:                                          \
        void run(ir::Module *module) const override; \
    }

COMMON_PASS(RemoveUnreachableInstructions);
COMMON_PASS(ControlFlowGraphAnalyzation);

class RemoveUnreachableBasicBlocks : public Pass {
public:
    void run(ir::Module *module) const override;

private:
    static void check_reachable(const std::shared_ptr<ir::BasicBlock> &basic_block,
                                std::unordered_map<std::shared_ptr<ir::BasicBlock>, bool> &reachable_map);
};

class DominanceAnalyzation : public Pass {
public:
    void run(ir::Module *module) const override;

private:
    static void build_dominance(std::shared_ptr<ir::Function> func);
    static void build_immediate_dominance(std::shared_ptr<ir::Function> func);
    static void build_dominance_frontier(std::shared_ptr<ir::Function> func);
    static void build_reachable(std::vector<std::shared_ptr<ir::BasicBlock>> &reachable,
                                const std::shared_ptr<ir::BasicBlock> &root,
                                const std::shared_ptr<ir::BasicBlock> &dominator);
    static void build_dominance_depth(std::shared_ptr<ir::BasicBlock> root, int current_depth);
};

class Mem2Reg : public Pass {
public:
    void run(ir::Module *module) const override;
};
}  // namespace opt::pass

#endif  // GEECEECEE_OPT_PASS_HPP
