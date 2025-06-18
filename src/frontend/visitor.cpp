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

void SymbolTable::insert(std::string name, SymbolType type, const std::shared_ptr<ir::Value> &val) const {
    auto p = std::make_pair(val, type);
    scopes.back()->emplace(name, p);
}
void SymbolTable::remove(const std::string &name) const { scopes.back()->erase(name); }
}  // namespace frontend::symbol_table

namespace frontend::visitor {

template <>
std::shared_ptr<GlobalVariable> Visitor::visit<NodeType::VAR_DEF, GlobalVariable, false>(ASTNodePtr &const_def) {
    logger::INFO("visit VAR_DEF");
    return nullptr;
}

template <>
std::shared_ptr<GlobalVariable> Visitor::visit<NodeType::CONST_DEF, GlobalVariable, false>(ASTNodePtr &const_def) {
    logger::INFO("visit CONST_DEF");
    return nullptr;
}

template <>
std::shared_ptr<Function> Visitor::visit<NodeType::FUNC_DEF, Function, false>(ASTNodePtr &func_def) {
    // TODO
    logger::INFO("visit FUNC_DEF");
    return nullptr;
}

template <>
std::list<std::shared_ptr<GlobalVariable>> Visitor::visit<NodeType::CONST_DECL, GlobalVariable, true>(
    ASTNodePtr &const_decl) {
    std::list<std::shared_ptr<GlobalVariable>> result_list;
    const auto &children = const_decl->get_children();

    if (std::holds_alternative<TokenPtr>(children[0])) {
        const TokenPtr &token = std::get<TokenPtr>(children[0]);
        if (token->get_type() != token_type::TokenType::CONSTTK) {
            logger::ERROR("[Visitor::visit] Expected CONSTTK token, but got ", token->get_type());
            __builtin_unreachable();
        }
    }

    std::shared_ptr<Type> base_ir_type = nullptr;
    try {
        const ASTNodePtr &b_type_node = std::get<ASTNodePtr>(children[1]);
        if (b_type_node->get_type() != NodeType::B_TYPE) {
            logger::ERROR("[Visitor::visit] Expected B_TYPE node, but got ", b_type_node->get_type());
            __builtin_unreachable();
        }

        const auto &b_type_children = b_type_node->get_children();
        const TokenPtr &type_token = std::get<TokenPtr>(b_type_children.front());
        const token_type::TokenType token_type = type_token->get_type();

        if (token_type == token_type::TokenType::INTTK) {
            base_ir_type = IntegerType::get(32);
        } else if (token_type == token_type::TokenType::FLOATTK) {
            base_ir_type = FloatType::get();
        } else {
            logger::ERROR("[Visitor::visit] Unsupported token type for BType: ", token_type);
            __builtin_unreachable();
        }
        cur_type = base_ir_type;
    } catch (const std::bad_variant_access e) {
        logger::ERROR("[Visitor::visit] AST structure error while parsing BType: ", e.what());
        __builtin_unreachable();
    }

    for (size_t i = 2; i < children.size(); i += 2) {
        const auto &child = children[i];
        if (std::holds_alternative<ASTNodePtr>(child)) {
            const ASTNodePtr &node = std::get<ASTNodePtr>(child);
            if (node->get_type() == NodeType::CONST_DEF) {
                auto global_var =
                    this->visit<NodeType::CONST_DEF, GlobalVariable, false>(const_cast<ASTNodePtr &>(node));
                if (global_var) {
                    result_list.push_back(global_var);
                }
            }
        }
    }

    return result_list;
}

template <>
std::list<std::shared_ptr<GlobalVariable>> Visitor::visit<NodeType::VAR_DECL, GlobalVariable, true>(
    ASTNodePtr &var_decl) {
    std::list<std::shared_ptr<GlobalVariable>> result_list;
    const auto &children = var_decl->get_children();
    std::shared_ptr<Type> base_ir_type = nullptr;

    try {
        const ASTNodePtr &b_type_node = std::get<ASTNodePtr>(children[0]);
        if (b_type_node->get_type() != NodeType::B_TYPE) {
            logger::ERROR("[Visitor::visit] Expected B_TYPE node, but got ", b_type_node->get_type());
            __builtin_unreachable();
        }

        const auto &b_type_children = b_type_node->get_children();
        const TokenPtr &type_token = std::get<TokenPtr>(b_type_children.front());
        const token_type::TokenType token_type = type_token->get_type();

        if (token_type == token_type::TokenType::INTTK) {
            base_ir_type = IntegerType::get(32);
        } else if (token_type == token_type::TokenType::FLOATTK) {
            base_ir_type = FloatType::get();
        } else {
            logger::ERROR("[Visitor::visit] Unsupported token type for BType: ", token_type);
            __builtin_unreachable();
        }
        cur_type = base_ir_type;
    } catch (const std::bad_variant_access e) {
        logger::ERROR("[Visitor::visit] AST structure error while parsing BType: ", e.what());
        __builtin_unreachable();
    }
    for (size_t i = 1; i < children.size(); i += 2) {
        const auto &child = children[i];
        if (std::holds_alternative<ASTNodePtr>(child)) {
            const ASTNodePtr &node = std::get<ASTNodePtr>(child);
            if (node->get_type() == NodeType::VAR_DEF) {
                auto global_var = this->visit<NodeType::VAR_DEF, GlobalVariable, false>(const_cast<ASTNodePtr &>(node));
                if (global_var) {
                    result_list.push_back(global_var);
                }
            }
        }
    }
    return result_list;
}

template <>
std::list<std::shared_ptr<GlobalVariable>> Visitor::visit<NodeType::DECL, GlobalVariable, true>(ASTNodePtr &decl) {
    auto &child_variant = decl->get_children().front();
    ASTNodePtr &node = std::get<ASTNodePtr>(child_variant);

    if (node->get_type() == NodeType::CONST_DECL) {
        return visit<NodeType::CONST_DECL, GlobalVariable, true>(node);
    }
    if (node->get_type() == NodeType::VAR_DECL) {
        return visit<NodeType::VAR_DECL, GlobalVariable, true>(node);
    }

    logger::ERROR("[Visitor::visit] node type ", node->get_type(), " is invalid for Decl");
    __builtin_unreachable();
}
}  // namespace frontend::visitor

namespace frontend::visitor {
void Visitor::visit(const ASTNodePtr &comp_unit) {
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
