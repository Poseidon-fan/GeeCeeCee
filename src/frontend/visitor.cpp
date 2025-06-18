#include "visitor.hpp"

#include <memory>
#include <optional>
#include <variant>

#include "../util.hpp"
#include "ast.hpp"

namespace frontend::symbol_table {
void SymbolTable::enter_scope() {
    scopes.emplace_back(std::make_unique<std::unordered_map<std::string, SymbolContent>>());
}
void SymbolTable::exit_scope() {
    if (scopes.size() <= 1) {
        logger::ERROR("[SymbolTable::exit_scope] can not exit global scope");
        throw std::runtime_error("[SymbolTable::exit_scope] can not exit global scope");
    }
    scopes.pop_back();
}

std::optional<SymbolTable::SymbolContent> SymbolTable::lookup(std::string name) {
    for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
        if (auto found = (*it)->find(name); found != (*it)->end()) {
            return found->second;
        }
    }
    return std::nullopt;
}

void SymbolTable::insert(std::string name, SymbolType type, const std::shared_ptr<ir::Value> &val) {
    auto p = std::make_pair(val, type);
    scopes.back()->emplace(name, p);
}
void SymbolTable::remove(const std::string &name) { scopes.back()->erase(name); }
}  // namespace frontend::symbol_table

namespace frontend::visitor {

template <>
std::shared_ptr<Function> Visitor::visit<NodeType::FUNC_DEF, Function, false>(ASTNodePtr &func_def) {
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
