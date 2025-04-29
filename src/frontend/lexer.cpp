#include "lexer.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <utility>

#include "token.hpp"

namespace frontend::token_matcher {
MatchResult Matcher::try_match_reserved(std::string_view text) {
    auto keywords = token_type::RESERVED_KEYWORDS();
    for (auto [keyword, token_type] : keywords) {
        auto keyword_len = keyword.size();
        if (keyword_len < text.size() && text.substr(0, keyword_len) == keyword &&
            (text[keyword_len] != '_' && !std::isalnum(text[keyword_len]))) {
            return std::make_pair(keyword_len, token_type);
        }
    }
    return std::nullopt;
}

MatchResult Matcher::try_match_identifier(std::string_view text) {
    if (text.empty() || (!std::isalpha(text[0]) && text[0] != '_')) {
        return std::nullopt;
    }
    size_t res_index = 1;
    while (res_index < text.size() && (std::isalnum(text[res_index]) || text[res_index] == '_')) {
        res_index++;
    }
    return std::make_pair(res_index, TokenType::IDENFR);
}

MatchResult Matcher::try_match_str_const(std::string_view text) {
    if (text.empty() || text[0] != '\"') {
        return std::nullopt;
    }
    size_t res_index = 1;
    while (res_index < text.size() && text[res_index] != '\"') {
        res_index++;
    }
    return std::make_pair(res_index + 1, TokenType::STRCON);
}

MatchResult Matcher::try_match_int_const(std::string_view text) {
    if (text.empty() || !std::isdigit(text[0])) {
        return std::nullopt;
    }
    size_t res;
    if (text[0] == '0' && text.size() > 1 && (text[1] == 'x' || text[1] == 'X')) {
        // hexadecimal constant
        res = 2;
        while (res < text.size() && std::isxdigit(text[res])) {
            res++;
        }
    } else if (text[0] == '0') {
        // octal constant
        res = 1;
        while (res < text.size() && std::isdigit(text[res]) && text[res] <= '7') {
            res++;
        }
    } else {
        // decimal constant
        res = 1;
        while (res < text.size() && std::isdigit(text[res])) {
            res++;
        }
    }
    return std::make_pair(res, TokenType::INTCON);
}

MatchResult Matcher::try_match_float_const(std::string_view text) {
    if (text.empty() || !std::isdigit(text[0])) {
        return std::nullopt;
    }
    auto cur_loc = text;
    bool has_hex = false;
    if (cur_loc[0] == '0' && (cur_loc[1] == 'x' || cur_loc[1] == 'X')) {
        cur_loc = cur_loc.substr(2);
        has_hex = true;
    }
    cur_loc = std::find_if(cur_loc.cbegin(), cur_loc.cend(), [has_hex](char ch) {
        return !::isdigit(ch) && ch != '.' && (!has_hex || ::tolower(ch) < 'a' || ::tolower(ch) > 'f');
    });
    if (std::tolower(cur_loc[0]) == 'e' || std::tolower(cur_loc[0]) == 'p') {
        cur_loc = cur_loc.substr(1);
        if (cur_loc[0] == '+' || cur_loc[0] == '-') {
            cur_loc = cur_loc.substr(1);
        }
        cur_loc = std::find_if_not(cur_loc.cbegin(), cur_loc.cend(), ::isdigit);
    }

    return std::make_pair(cur_loc.cbegin() - text.cbegin(), TokenType::FLOATCON);
}

MatchResult Matcher::try_match_delimiter(std::string_view text) {
    auto keywords = token_type::DELIMITER_KEYWORDS();
    for (auto [keyword, token_type] : keywords) {
        auto keyword_len = keyword.size();
        if (keyword_len < text.size() && text.substr(0, keyword_len) == keyword) {
            return std::make_pair(keyword_len, token_type);
        }
    }
    return std::nullopt;
}

}  // namespace frontend::token_matcher
