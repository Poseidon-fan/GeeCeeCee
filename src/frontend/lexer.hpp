#ifndef GEECEECEE_FRONTEND_LEXER_HPP
#define GEECEECEE_FRONTEND_LEXER_HPP

#include <cstddef>
#include <functional>
#include <optional>
#include <string_view>
#include <utility>

#include "token.hpp"

namespace frontend::token_matcher {
using TokenType = token_type::TokenType;
using MatchResult = std::optional<std::pair<size_t, TokenType>>;

class Matcher {
public:
    static MatchResult try_match_reserved(std::string_view text);
    static MatchResult try_match_identifier(std::string_view text);
    static MatchResult try_match_str_const(std::string_view text);
    static MatchResult try_match_int_const(std::string_view text);
    static MatchResult try_match_float_const(std::string_view text);
    static MatchResult try_match_delimiter(std::string_view text);
};

const std::function<MatchResult(std::string_view)> MACHERS[] = {
    Matcher::try_match_reserved,
    Matcher::try_match_identifier,
    Matcher::try_match_str_const,
    Matcher::try_match_float_const,
    Matcher::try_match_int_const,
    Matcher::try_match_delimiter,
};

inline MatchResult match_one_token(std::string_view text) {
    for (const auto &matcher : MACHERS) {
        auto resulr = matcher(text);
        if (resulr.has_value()) {
            return resulr;
        }
    }
    return std::nullopt;
}
}  // namespace frontend::token_matcher

namespace frontend::lexer {
class Lexer {};
}  // namespace frontend::lexer

#endif  // GEECEECEE_FRONTEND_LEXER_HPP