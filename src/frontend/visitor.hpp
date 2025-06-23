#ifndef GEECEECEE_FRONTEND_VISITOR_HPP
#define GEECEECEE_FRONTEND_VISITOR_HPP

#include <list>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../ir/mod.hpp"
#include "ast.hpp"

namespace frontend::symbol_table {
enum class SymbolType { CON, VAR, FUNC };
class SymbolTable {
    using SymbolContent = std::pair<std::shared_ptr<ir::Value>, SymbolType>;

public:
    void enter_scope();
    void exit_scope();
    void insert(std::string name, SymbolType type, const std::shared_ptr<ir::Value> &val) const;
    [[nodiscard]] std::optional<SymbolContent> lookup(std::string name);
    void remove(const std::string &name) const;

    SymbolTable() { enter_scope(); }

private:
    /*
     * vector: layer. specifically, the 0th layer is the global scope.
     * map: symbol name -> symbol result
     */
    std::vector<std::unique_ptr<std::unordered_map<std::string, SymbolContent>>> scopes;
};
}  // namespace frontend::symbol_table

namespace frontend::visitor {
using namespace ast;
using namespace ir;
using namespace symbol_table;

class Visitor {
public:
    explicit Visitor(Module *module) : module(module) {}
    void visit(const ASTNodePtr &comp_unit);
    enum class VisitPattern { SINGLE, LIST };

private:
    // Visit a specific ASTNode type and return a value.
    // `node_type`: The type of the ASTNode to visit.
    // `value`: The type of the value returned by the visitor. It must be a type that inherits from `Value`.
    // `is_list`: A flag indicating whether the returned value is a list.
    template <NodeType node_type, typename value, VisitPattern pattern>
    [[nodiscard]] auto visit(ASTNodePtr &) -> std::enable_if_t<
        std::is_base_of_v<Value, value>,
        std::conditional_t<pattern == VisitPattern::LIST, std::list<std::shared_ptr<value>>, std::shared_ptr<value>>> {
        logger::ERROR("[Visitor::visit<", node_type, ">] method not implemented");
        __builtin_unreachable();
    }
    static std::shared_ptr<Type> parse_type(const ASTNodePtr &type_node);
    static std::shared_ptr<Value> make_conversion(const std::shared_ptr<Value> &from,
                                                  const std::shared_ptr<Type> &to,
                                                  const std::shared_ptr<BasicBlock> &basic_block);

    // calculate the type of a variable, based on `cur_b_type`
    // pass an iterator range of `GrammarNode`
    std::shared_ptr<Type> get_var_type(GrammarNodeIterator begin, GrammarNodeIterator end);

    // calculate exp constant value
    template <NodeType node_type, typename value_type>
    auto cal_exp_val(const ASTNodePtr &) -> value_type {
        static_assert(std::is_same_v<value_type, int> || std::is_same_v<value_type, float>);
        logger::ERROR("[Visitor::cal_exp_val] unimplemented node type: ", node_type);
        __builtin_unreachable();
    }

    std::string gen_var_cnt();
    std::string gen_label_cnt();
    void reset_cnt();

private:
    Module *module;
    SymbolTable symbol_table;
    std::shared_ptr<BasicBlock> cur_basic_block;
    std::shared_ptr<Function> cur_function;
    std::shared_ptr<BasicBlock> true_basic_block;
    std::shared_ptr<BasicBlock> false_basic_block;
    std::list<std::shared_ptr<BasicBlock>> loop_entry_blocks;
    std::list<std::shared_ptr<BasicBlock>> loop_exit_blocks;
    std::shared_ptr<Type> cur_b_type;
    bool func_arg_init;
};
}  // namespace frontend::visitor

#endif
