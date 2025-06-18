#include "visitor.hpp"

#include <memory>
#include <variant>

#include "../util.hpp"
#include "ast.hpp"

namespace frontend::visitor {

template <>
std::shared_ptr<Function> Visitor::visit<NodeType::FUNC_DEF, Function, false>(ASTNodePtr &node) {
    // TODO
    logger::INFO("visit FUNC_DEF");
    return nullptr;
}
}  // namespace frontend::visitor

namespace frontend::visitor {
void Visitor::visit(ASTNodePtr &comp_unit) {
    // clang-format off
    comp_unit->for_each_child([this](auto &&child) {
        std::visit(overloaded{
            [this](ASTNodePtr &node) {
                if (node->get_type() == NodeType::FUNC_DEF) {
                    module->add_function(visit<NodeType::FUNC_DEF, Function, false>(node));
                } else if (node->get_type() == NodeType::DECL) {
                    module->add_global_variables(visit<NodeType::DECL, GlobalVariable, true>(node));
                } else {
                    logger::ERROR("[Visitor::visit] node type", node->get_type(), " is invalid for CompUnit");
                    __builtin_unreachable();
                }
            },
            [](TokenPtr &) {
                logger::ERROR("[Visitor::visit] token is invalid for CompUnit");
                __builtin_unreachable();
            }},
    child);
    });
    // clang-format on
}
}  // namespace frontend::visitor
