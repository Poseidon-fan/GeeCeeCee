#include "visitor.hpp"

#include <cassert>
#include <cstddef>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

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
std::list<std::shared_ptr<BasicBlock>> Visitor::visit<NodeType::BLOCK, BasicBlock, true>(ASTNodePtr &block) {
    // Block -> '{' {BlockItem} '}'
    symbol_table.enter_scope();
    cur_basic_block = std::make_shared<BasicBlock>(cur_function, gen_label_cnt());
    // alloca for function arguments
    if (!func_arg_init) {
        for (auto &arg : cur_function->get_arguments()) {
            auto alloca = Alloca::create(cur_basic_block, arg->get_type(), gen_var_cnt());
            auto store = Store::create(cur_basic_block, arg, alloca);
            cur_basic_block->add_instructions({alloca, store});
            symbol_table.insert(arg->get_name(), SymbolType::VAR, alloca);
        }
        func_arg_init = true;
    }

    std::list<std::shared_ptr<BasicBlock>> basic_block_list;

    block->for_each_child([this, &basic_block_list](auto &&child) {
        std::visit(
            overloaded{
                [this, &basic_block_list](ASTNodePtr &node) {
                    // BlockItem
                    auto &item = std::get<ASTNodePtr>(node->get_children().front());

                    // Stmt could generate basic blocks or instructions.
                    // need to judge inside
                    if (item->get_type() == NodeType::STMT) {
                        auto &stmt = std::get<ASTNodePtr>(item->get_children().front());
                        if (stmt->get_type() == NodeType::BLOCK || stmt->get_type() == NodeType::IF_STMT ||
                            stmt->get_type() == NodeType::WHILE_STMT) {
                            // Block, IfStmt, WhileStmt generate blocks
                            basic_block_list.push_back(cur_basic_block);
                            cur_basic_block = nullptr;
                            basic_block_list.splice(basic_block_list.end(),
                                                    visit<NodeType::STMT, BasicBlock, true>(item));
                            cur_basic_block = std::make_shared<BasicBlock>(cur_function, gen_label_cnt());
                        } else {
                            // otherwise, generate instructions in current scope
                            cur_basic_block->add_instructions(visit<NodeType::STMT, Instruction, true>(item));
                        }
                    } else {
                        // Decl generates instructions
                        cur_basic_block->add_instructions(visit<NodeType::DECL, Instruction, true>(item));
                    }
                },
                [](TokenPtr &token) {
                    if (token->get_type() != token_type::TokenType::LBRACE &&
                        token->get_type() != token_type::TokenType::RBRACE) {
                        logger::ERROR(
                            "[Visitor::visit] Unexpected token type: ", token->get_type(), " when visiting Block");
                        __builtin_unreachable();
                    }
                }},
            child);
    });
    // collect last block
    basic_block_list.push_back(cur_basic_block);
    cur_basic_block = nullptr;
    symbol_table.exit_scope();
    return basic_block_list;
}

template <>
std::list<std::shared_ptr<Instruction>> Visitor::visit<NodeType::RETURN_STMT, Instruction, true>(
    ASTNodePtr &return_stmt) {
    // ReturnStmt -> 'return' Exp ';'
    if (std::holds_alternative<ASTNodePtr>(return_stmt->get_children().back())) {
        // TODO
        logger::WARN("return stmt with exp not implemented");
    }
    // 'return' ';'
    return {Ret::create(cur_basic_block)};
}

template <>
std::list<std::shared_ptr<Instruction>> Visitor::visit<NodeType::STMT, Instruction, true>(ASTNodePtr &stmt) {
    auto &child = std::get<ASTNodePtr>(stmt->get_children().front());
    switch (child->get_type()) {
        case NodeType::ASSIGN_STMT:
            return visit<NodeType::ASSIGN_STMT, Instruction, true>(child);
        case NodeType::BREAK_STMT:
            return visit<NodeType::BREAK_STMT, Instruction, true>(child);
        case NodeType::CONTINUE_STMT:
            return visit<NodeType::CONTINUE_STMT, Instruction, true>(child);
        case NodeType::RETURN_STMT:
            return visit<NodeType::RETURN_STMT, Instruction, true>(child);
        case NodeType::EXP_STMT:
            return visit<NodeType::EXP_STMT, Instruction, true>(child);
        default:
            logger::ERROR("[Visitor::visit<STMT, Instruction, true>] Unexpected stmt type: ", stmt->get_type());
            __builtin_unreachable();
    }
}

template <>
std::shared_ptr<Argument> Visitor::visit<NodeType::FUNC_F_PARAM, Argument, false>(ASTNodePtr &func_f_param) {
    // FuncFParam -> BType Ident ['[' ']' {'[' Exp ']'}]
    std::string arg_name;
    std::shared_ptr<Type> arg_type;
    std::list<std::shared_ptr<ConstantInt>> dims;
    bool is_array = false;

    // clang-format off
    func_f_param->for_each_child([this, &arg_type, &arg_name, &dims, &is_array](auto &&child) {
        std::visit(overloaded{
            [this, &arg_type, &dims](ASTNodePtr &node) {
                if (node->get_type() == NodeType::B_TYPE) {
                    // BType
                    arg_type = parse_type(node);
                } else if (node->get_type() == NodeType::EXP) {
                    // Exp
                    auto exp = std::dynamic_pointer_cast<ConstantInt>(visit<NodeType::EXP, Constant, false>(node));
                    dims.push_back(exp);
                }
            },
            [&arg_name, &is_array](TokenPtr &token) {
                if (token->get_type() == token_type::TokenType::IDENFR) {
                    arg_name = token->get_content();
                } else if (token->get_type() == token_type::TokenType::LBRACK) {
                    // '['
                    is_array = true;
                }
            }},
            child);
    });
    // clang-format on

    if (arg_name.empty() || !arg_type) {
        logger::ERROR("[Visitor::visit] Incomplete FUNC_F_PARAM node");
        return nullptr;
    }

    if (is_array) {
        for (auto &dim : dims) {
            arg_type = ArrayType::get(arg_type, dim->get_val());
        }
        // TODO: check
        arg_type = PointerType::get(arg_type);
    }

    return std::make_shared<Argument>(arg_type, arg_name);
}

template <>
std::list<std::shared_ptr<Argument>> Visitor::visit<NodeType::FUNC_F_PARAMS, Argument, true>(
    ASTNodePtr &func_f_params) {
    // FuncFParams -> FuncFParam {',' FuncFParam}
    std::list<std::shared_ptr<Argument>> result_list;

    // clang-format off
    func_f_params->for_each_child([this, &result_list](auto &&child) {
        std::visit(overloaded{
            [this, &result_list](ASTNodePtr &node) {
                result_list.push_back(visit<NodeType::FUNC_F_PARAM, Argument, false>(node));
            },
            [](TokenPtr &token) {
                if (token->get_type() != token_type::TokenType::COMMA) {
                    logger::ERROR("[Visitor::visit] Unexpected token type: ", token->get_type(), " when visiting FUNC_F_PARAMS");
                    __builtin_unreachable();
                }
            }
        }, child);
    });
    // clang-format on

    return result_list;
}

template <>
std::shared_ptr<Function> Visitor::visit<NodeType::FUNC_DEF, Function, false>(ASTNodePtr &func_def) {
    // FuncDef -> FuncType Ident '(' [FuncFParams] ')' Block
    auto &children = func_def->get_children();

    // make a fake function type to initialize the function and insert to symbol table
    // fill the func type after construct the arguments
    const auto func_name = std::get<TokenPtr>(children[1])->get_content();
    cur_function = std::make_shared<Function>(PlaceholderType::get(), func_name);
    symbol_table.insert(func_name, SymbolType::FUNC, cur_function);

    // visit arguments
    auto arguments = children.size() == 6
                         ? visit<NodeType::FUNC_F_PARAMS, Argument, true>(std::get<ASTNodePtr>(children[3]))
                         : std::list<std::shared_ptr<Argument>>();
    // get param types
    std::vector<std::shared_ptr<Type>> param_types;
    param_types.reserve(arguments.size());
    std::transform(
        arguments.begin(), arguments.end(), std::back_inserter(param_types), [](auto &arg) { return arg->get_type(); });
    const auto return_type = parse_type(std::get<ASTNodePtr>(children[0]));
    const auto func_type = FunctionType::get(return_type, param_types);
    cur_function->set_type(func_type);
    cur_function->set_arguments(std::vector<std::shared_ptr<Argument>>(arguments.begin(), arguments.end()));

    // enter a new scope
    symbol_table.enter_scope();
    func_arg_init = false;

    // Block
    auto basic_block_list = visit<NodeType::BLOCK, BasicBlock, true>(std::get<ASTNodePtr>(children.back()));
    cur_function->set_basic_blocks(
        std::vector<std::shared_ptr<BasicBlock>>(basic_block_list.begin(), basic_block_list.end()));

    // exit scope
    symbol_table.exit_scope();

    return cur_function;
}

template <>
std::list<std::shared_ptr<GlobalVariable>> Visitor::visit<NodeType::CONST_DECL, GlobalVariable, true>(
    ASTNodePtr &const_decl) {
    // ConstDecl -> 'const' BType ConstDef {',' ConstDef} ';'
    std::list<std::shared_ptr<GlobalVariable>> result_list;
    const auto &children = const_decl->get_children();

    // 'const'
    if (std::holds_alternative<TokenPtr>(children[0])) {
        const auto &token = std::get<TokenPtr>(children[0]);
        if (token->get_type() != token_type::TokenType::CONSTTK) {
            logger::ERROR("[Visitor::visit] Expected CONSTTK token, but got ", token->get_type());
            __builtin_unreachable();
        }
    }

    // BType
    cur_type = parse_type(std::get<ASTNodePtr>(children[1]));

    // ConstDef
    for (size_t i = 2; i < children.size(); i += 2) {
        const auto &child = children[i];
        if (std::holds_alternative<ASTNodePtr>(child)) {
            const auto &node = std::get<ASTNodePtr>(child);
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
    // VarDecl -> BType VarDef {',' VarDef} ';'
    std::list<std::shared_ptr<GlobalVariable>> result_list;
    auto &children = var_decl->get_children();

    // BType
    const ASTNodePtr &b_type_node = std::get<ASTNodePtr>(children[0]);
    if (b_type_node->get_type() != NodeType::B_TYPE) {
        logger::ERROR("[Visitor::visit] Expected B_TYPE node, but got ", b_type_node->get_type());
        __builtin_unreachable();
    }
    cur_type = parse_type(b_type_node);

    for (size_t i = 1; i < children.size(); i += 2) {
        auto &child = children[i];
        if (std::holds_alternative<ASTNodePtr>(child)) {
            auto &node = std::get<ASTNodePtr>(child);
            if (node->get_type() == NodeType::VAR_DEF) {
                auto global_var = this->visit<NodeType::VAR_DEF, GlobalVariable, false>(node);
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
    // Decl -> ConstDecl | VarDecl

    // clang-format off
    std::list<std::shared_ptr<GlobalVariable>> result_list;
    decl->for_each_child([this, &result_list](auto &&child) {
        std::visit(overloaded{
            [this, &result_list](ASTNodePtr &node) {
                if (node->get_type() == NodeType::CONST_DECL) {
                    auto const_vars = visit<NodeType::CONST_DECL, GlobalVariable, true>(node);
                    result_list.splice(result_list.end(), const_vars);
                } else {
                    auto var_vars = visit<NodeType::VAR_DECL, GlobalVariable, true>(node);
                    result_list.splice(result_list.end(), var_vars);
                }
            },
            [](const TokenPtr &token) {
                logger::ERROR("[Visitor::visit] unexpected token type ", token->get_type(), " in Decl");
                __builtin_unreachable();
            }
        }, child);
    });
    //clang-format on

    return result_list;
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

#ifdef ENABLE_LOG
    auto content = module->to_string();
    auto path = logger::log_to_file("llvm.txt", content);
    logger::INFO("llvm is saved to ", path);
#endif
}

std::shared_ptr<Type> Visitor::parse_type(const ASTNodePtr &type_node) {
    if (type_node->get_type() != NodeType::B_TYPE && type_node->get_type() != NodeType::FUNC_TYPE) {
        logger::ERROR("[Visitor::parseType] Expected B_TYPE or FUNC_TYPE node, but got ", type_node->get_type());
    }

    switch (std::get<TokenPtr>(type_node->get_children().front())->get_type()) {
        case token_type::TokenType::INTTK:
            return IntegerType::get(32);
        case token_type::TokenType::FLOATTK:
            return FloatType::get();
        case token_type::TokenType::VOIDTK:
            return VoidType::get();
        default:
            logger::ERROR("unexpected token type ", std::get<TokenPtr>(type_node->get_children().front())->get_type());
            __builtin_unreachable();
    }
}

std::shared_ptr<Value> Visitor::make_conversion(const std::shared_ptr<Value> &from,
                                                const std::shared_ptr<Type> &to,
                                                const std::shared_ptr<BasicBlock> &basic_block) {
    if (from->get_type() == to) {
        return from;
    }
    if (to == IntegerType::get(32)) {
        return FPToSI::create(basic_block, from, to);
    } else if (to == FloatType::get()) {
        return SIToFP::create(basic_block, from, to);
    } else {
        logger::ERROR("[Visitor::make_conversion] conversion from ", from->get_type(), " to ", to, " is not supported");
        __builtin_unreachable();
    }
}

static int var_cnt = 0;
static int label_cnt = 0;

std::string Visitor::gen_var_cnt() { return std::to_string(var_cnt++); }

std::string Visitor::gen_label_cnt() { return std::to_string(label_cnt++); }

void Visitor::reset_cnt() {
    var_cnt = 0;
    label_cnt = 0;
}

}  // namespace frontend::visitor
