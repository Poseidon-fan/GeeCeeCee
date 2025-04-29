#ifndef GEECEECEE_FRONTEND_TOKEN_HPP
#define GEECEECEE_FRONTEND_TOKEN_HPP

#include <string>
#include <vector>

#include "../util.hpp"

namespace frontend::token_type {
// clang-format off
PRETTY_PRINT_ENUM_CLASS(TokenType, "%s", 
    // identifier
    IDENFR,

    // const value
    INTCON, FLOATCON, STRCON,

    // reserved
    MAINTK, CONSTTK, INTTK, FLOATTK, BREAKTK, CONTINUETK, IFTK,
    ELSETK, WHILETK, RETURNTK, VOIDTK,

    // delimiter
    NOT, AND, OR, PLUS, MINU, MULT, DIV,
    MOD, LSS, LEQ, GRE, GEQ, EQL, NEQ,
    ASSIGN, SEMICN, COMMA, LPARENT, RPARENT, LBRACK, RBRACK,
    LBRACE, RBRACE
)
// clang-format on

// enum class TokenType {
//     // clang-format off
//     // identifier
//     IDENFR,

//     // const value
//     INTCON, FLOATCON, STRCON,

//     // reserved
//     MAINTK, CONSTTK, INTTK, FLOATTK, BREAKTK, CONTINUETK, IFTK,
//     ELSETK, WHILETK, RETURNTK, VOIDTK,

//     // delimiter
//     NOT, AND, OR, PLUS, MINU, MULT, DIV,
//     MOD, LSS, LEQ, GRE, GEQ, EQL, NEQ,
//     ASSIGN, SEMICN, COMMA, LPARENT, RPARENT, LBRACK, RBRACK,
//     LBRACE, RBRACE,
//     // clang-format on
// };

constexpr const static auto RESERVED_KEYWORDS = []() {
    auto keywords = std::vector<std::pair<std::string, TokenType>>{
        {"main", TokenType::MAINTK},
        {"const", TokenType::CONSTTK},
        {"int", TokenType::INTTK},
        {"float", TokenType::FLOATTK},
        {"break", TokenType::BREAKTK},
        {"continue", TokenType::CONTINUETK},
        {"if", TokenType::IFTK},
        {"else", TokenType::ELSETK},
        {"while", TokenType::WHILETK},
        {"return", TokenType::RETURNTK},
        {"void", TokenType::VOIDTK},
    };
    return keywords;
};

constexpr const static auto DELIMITER_KEYWORDS = []() {
    auto keywords = std::vector<std::pair<std::string, TokenType>>{
        {"!", TokenType::NOT},    {"&&", TokenType::AND},    {"||", TokenType::OR},     {"+", TokenType::PLUS},
        {"-", TokenType::MINU},   {"*", TokenType::MULT},    {"/", TokenType::DIV},     {"%", TokenType::MOD},
        {"<", TokenType::LSS},    {"<=", TokenType::LEQ},    {">", TokenType::GRE},     {">=", TokenType::GEQ},
        {"==", TokenType::EQL},   {"!=", TokenType::NEQ},    {"=", TokenType::ASSIGN},  {";", TokenType::SEMICN},
        {",", TokenType::COMMA},  {"(", TokenType::LPARENT}, {")", TokenType::RPARENT}, {"[", TokenType::LBRACK},
        {"]", TokenType::RBRACK}, {"{", TokenType::LBRACE},  {"}", TokenType::RBRACE},
    };
    // clang-format off
    // sort to match long word whith priority
    std::sort(keywords.begin(), keywords.end(), [](const auto &a, const auto &b) { 
        return a.first.size() > b.first.size(); 
    });
    // clang-format on
    return keywords;
};

}  // namespace frontend::token_type

namespace frontend::token {
using TokenType = token_type::TokenType;

class Token {
public:
    explicit Token(TokenType type, std::string content, size_t line)
        : type(type), content(std::move(content)), line(line) {}
    [[nodiscard]] inline bool is_type(const TokenType &t) const { return type == t; }
    [[nodiscard]] inline const std::string &get_content() const { return content; }
    [[nodiscard]] inline size_t get_line() const { return line; }

private:
    TokenType type;
    std::string content;
    size_t line;
};
}  // namespace frontend::token

#endif  // GEECEECEE_FRONTEND_TOKEN_HPP