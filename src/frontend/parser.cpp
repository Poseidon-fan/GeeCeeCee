#include "parser.hpp"

namespace frontend::parser {
GrammarNode Parser::parse() {
    auto gen = grammar::generator<NodeType::COMP_UNIT>();
    auto res = gen(this->lexer);
    if (!res.has_value()) {
        logger::ERROR("[Parser::parse] parse failed");
        throw std::runtime_error("parse failed");
    }
    return std::move(res.value());
}
}  // namespace frontend::parser