#include <unordered_map>

#include "ast.hpp"
#include "token.hpp"

namespace frontend::grammar {
constexpr auto OPTION = CollectorOperator::OPTION;
constexpr auto SEVERAL = CollectorOperator::SEVERAL;
const std::unordered_map<NodeType, GrammarNodeCollector> COLLECTORS{
    {NodeType::CompUnit, (collector<NodeType::Decl>() | collector<NodeType::FuncDef>()) * SEVERAL},
    {NodeType::Decl, collector<TokenType::INTTK>() + collector<TokenType::MAINTK>() * SEVERAL},
    {NodeType::FuncDef, collector<TokenType::INTTK>() * OPTION},
};
}  // namespace frontend::grammar

namespace frontend::grammar {
GrammarNodeCollector operator|(const GrammarNodeCollector &lhs, const GrammarNodeCollector &rhs) {
    return [lhs, rhs](Lexer *lexer) -> std::optional<std::vector<GrammarNode>> {
        lexer->branch();
        if (auto result = lhs(lexer)) {
            lexer->commit();
            return {std::move(result.value())};
        } else {
            lexer->rollback();
            if (auto result = rhs(lexer)) {
                return {std::move(result.value())};
            }
            return std::nullopt;
        }
    };
}

GrammarNodeCollector operator+(const GrammarNodeCollector &lhs, const GrammarNodeCollector &rhs) {
    return [lhs, rhs](Lexer *lexer) -> std::optional<std::vector<GrammarNode>> {
        auto tmp1 = lhs(lexer);
        if (!tmp1.has_value()) {
            return std::nullopt;
        }
        auto tmp2 = rhs(lexer);
        if (!tmp2.has_value()) {
            return std::nullopt;
        }
        auto res1 = std::move(tmp1.value());
        auto res2 = std::move(tmp2.value());
        res1.insert(res1.end(), std::make_move_iterator(res2.begin()), std::make_move_iterator(res2.end()));
        return res1;
    };
}

GrammarNodeCollector operator*(const GrammarNodeCollector &gen, const CollectorOperator &op) {
    return [gen, op](Lexer *lexer) -> std::optional<std::vector<GrammarNode>> {
        switch (op) {
            case CollectorOperator::OPTION: {
                if (auto result = gen(lexer)) {
                    return {std::move(result.value())};
                }
                return std::vector<GrammarNode>();
            }
            case CollectorOperator::SEVERAL: {
                std::vector<GrammarNode> res;
                while (auto result = gen(lexer)) {
                    res.insert(res.end(),
                               std::make_move_iterator(result.value().begin()),
                               std::make_move_iterator(result.value().end()));
                }
                return res;
            }
        }
    };
}

}  // namespace frontend::grammar
