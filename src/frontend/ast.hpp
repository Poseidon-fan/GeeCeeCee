#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <variant>
#include <vector>

#include "lexer.hpp"
#include "token.hpp"
namespace frontend::ast_type {
enum class NodeType { CompUnit, FuncDef, Decl };

inline std::ostream &operator<<(std::ostream &os, const NodeType &type) {
    const static std::unordered_map<NodeType, std::string> node_type_to_string_map{
        {NodeType::CompUnit, "CompUnit"},
        {NodeType::FuncDef, "FuncDef"},
        {NodeType::Decl, "Decl"},
    };
    if (const auto it = node_type_to_string_map.find(type); it != node_type_to_string_map.end()) {
        os << it->second;
        return os;
    }
    logger::ERROR("[NodeType::operator<<] unknown node type");
    return os;
}

}  // namespace frontend::ast_type

namespace frontend::ast {
class ASTNode;
using NodeType = ast_type::NodeType;
using Token = token::Token;
using ASTNodePtr = std::unique_ptr<ASTNode>;
using TokenPtr = std::unique_ptr<Token>;
using GrammarNode = std::variant<ASTNodePtr, TokenPtr>;

class ASTNode {
public:
    explicit ASTNode(NodeType type) : type(type) {}

    inline void set_children(std::vector<GrammarNode> &&children) { this->children = std::move(children); }

private:
    NodeType type;
    std::vector<GrammarNode> children;
};
}  // namespace frontend::ast

namespace frontend::grammar {
using namespace frontend::ast;
using namespace frontend::lexer;
using GrammarNodeCollector = std::function<std::optional<std::vector<GrammarNode>>(Lexer *)>;
using GrammarNodeGenerator = std::function<std::optional<ASTNodePtr>(Lexer *)>;

extern const std::unordered_map<NodeType, GrammarNodeCollector> COLLECTORS;

enum class CollectorOperator { OPTION, SEVERAL };

inline GrammarNodeCollector operator+(const GrammarNodeCollector &lhs, const GrammarNodeCollector &rhs);
inline GrammarNodeCollector operator|(const GrammarNodeCollector &lhs, const GrammarNodeCollector &rhs);
inline GrammarNodeCollector operator*(const GrammarNodeCollector &gen, const CollectorOperator &op);

template <NodeType type>
GrammarNodeGenerator generator() {
    return [](Lexer *lexer) -> std::optional<ASTNodePtr> {
        auto it = COLLECTORS.find(type);
        if (it == COLLECTORS.end()) {
            logger::ERROR("[GrammarNodeGenerator::generator] node type ", type, " not implemented");
            return std::nullopt;
        }
        auto col = it->second;
        auto children = col(lexer);
        if (!children.has_value()) {
            return std::nullopt;
        }
        auto node = std::make_unique<ASTNode>(type);
        node->set_children(std::move(children.value()));
        return std::move(node);
    };
}

template <TokenType type>
GrammarNodeCollector collector() {
    return [](Lexer *lexer) -> std::optional<std::vector<GrammarNode>> {
        auto token = lexer->next_assert(type);
        if (!token.has_value()) {
            return std::nullopt;
        }
        std::vector<GrammarNode> result;
        result.emplace_back(std::make_unique<Token>(std::move(token.value())));
        return result;
    };
}

template <NodeType type>
GrammarNodeCollector collector() {
    return [](Lexer *lexer) -> std::optional<std::vector<GrammarNode>> {
        auto node = generator<type>()(lexer);
        if (!node.has_value()) {
            return std::nullopt;
        }
        std::vector<GrammarNode> result;
        result.emplace_back(std::move(node.value()));
        return result;
    };
}

}  // namespace frontend::grammar
