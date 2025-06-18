#ifndef GEECEECEE_FRONTEND_VISITOR_HPP
#define GEECEECEE_FRONTEND_VISITOR_HPP

#include <list>
#include <memory>
#include <type_traits>

#include "../ir/mod.hpp"
#include "ast.hpp"

namespace frontend::visitor {
using namespace ast;
using namespace ir;

class Visitor {
public:
    explicit Visitor(Module *module) : module(module) {}

    void visit(ASTNodePtr &comp_unit);

private:
    template <NodeType node_type, typename value, bool is_list>
    auto visit(ASTNodePtr &)
        -> std::enable_if_t<std::is_base_of_v<Value, value>,
                            std::conditional_t<is_list, std::list<std::shared_ptr<value>>, std::shared_ptr<value>>> {
        logger::ERROR("[Visitor::visit<", node_type, ">] method not implemented");
        __builtin_unreachable();
    }

private:
    Module *module;
    std::shared_ptr<BasicBlock> cur_basic_block;
    std::shared_ptr<Function> cur_function;
};
}  // namespace frontend::visitor

#endif
