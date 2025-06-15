#include <unordered_map>

#include "ast.hpp"
#include "token.hpp"

namespace frontend::grammar {
constexpr auto OPTION = CollectorOperator::OPTION;
constexpr auto SEVERAL = CollectorOperator::SEVERAL;
const std::unordered_map<NodeType, GrammarNodeCollector> COLLECTORS{
    // CompUnit -> (Decl | FuncDef) [CompUnit]
    {NodeType::COMP_UNIT,
     (collector<NodeType::DECL>() | collector<NodeType::FUNC_DEF>()) + collector<NodeType::COMP_UNIT>() * OPTION},

    // Decl -> ConstDecl | VarDecl
    {NodeType::DECL, collector<NodeType::CONST_DECL>() | collector<NodeType::VAR_DECL>()},

    // FuncDef -> FuncType Ident '(' [FuncFParams] ')' Block
    {NodeType::FUNC_DEF,
     collector<NodeType::FUNC_TYPE>() + collector<TokenType::IDENFR>() + collector<TokenType::LPARENT>() +
         (collector<NodeType::FUNC_F_PARAMS>()) * OPTION + collector<TokenType::RPARENT>() +
         collector<NodeType::BLOCK>()},

    // ConstDecl -> 'const' BType ConstDef {',' ConstDef} ';'
    {NodeType::CONST_DECL,
     collector<TokenType::CONSTTK>() + collector<NodeType::B_TYPE>() + collector<NodeType::CONST_DEF>() +
         (collector<TokenType::COMMA>() + collector<NodeType::CONST_DEF>()) * SEVERAL + collector<TokenType::SEMICN>()},

    // BType -> 'int' | 'float'
    {NodeType::B_TYPE, collector<TokenType::INTTK>() | collector<TokenType::FLOATTK>()},

    // ConstDef -> Ident {'[' ConstExp ']'} '=' ConstInitVal
    {NodeType::CONST_DEF,
     collector<TokenType::IDENFR>() +
         (collector<TokenType::LBRACK>() + collector<NodeType::CONST_EXP>() + collector<TokenType::RBRACK>()) *
             SEVERAL +
         collector<TokenType::ASSIGN>() + collector<NodeType::CONST_INIT_VAL>()},

    // ConstInitVal -> ConstExp | '{' [ConstInitVal {',' ConstInitVal}] '}'
    {NodeType::CONST_INIT_VAL,
     collector<NodeType::CONST_EXP>() |
         (collector<TokenType::LBRACE>() +
          (collector<NodeType::CONST_INIT_VAL>() +
           (collector<TokenType::COMMA>() + collector<NodeType::CONST_INIT_VAL>()) * SEVERAL) *
              OPTION +
          collector<TokenType::RBRACE>())},

    // VarDecl -> BType VarDef {',' VarDef} ';'
    {NodeType::VAR_DECL,
     collector<NodeType::B_TYPE>() + collector<NodeType::VAR_DEF>() +
         (collector<TokenType::COMMA>() + collector<NodeType::VAR_DEF>()) * SEVERAL + collector<TokenType::SEMICN>()},

    // VarDef -> Ident {'[' ConstExp ']'} ['=' InitVal]
    {NodeType::VAR_DEF,
     collector<TokenType::IDENFR>() +
         (collector<TokenType::LBRACK>() + collector<NodeType::CONST_EXP>() + collector<TokenType::RBRACK>()) *
             SEVERAL +
         (collector<TokenType::ASSIGN>() + collector<NodeType::INIT_VAL>()) * OPTION},

    // InitVal -> Exp | '{' [InitVal {',' InitVal}] '}'
    {NodeType::INIT_VAL,
     collector<NodeType::EXP>() | (collector<TokenType::LBRACE>() +
                                   (collector<NodeType::INIT_VAL>() +
                                    (collector<TokenType::COMMA>() + collector<NodeType::INIT_VAL>()) * SEVERAL) *
                                       OPTION +
                                   collector<TokenType::RBRACE>())},

    // FuncType -> 'void' | 'int' | 'float'
    {NodeType::FUNC_TYPE,
     collector<TokenType::VOIDTK>() | collector<TokenType::INTTK>() | collector<TokenType::FLOATTK>()},

    // FuncFParams -> FuncFParam {',' FuncFParam}
    {NodeType::FUNC_F_PARAMS,
     collector<NodeType::FUNC_F_PARAM>() +
         (collector<TokenType::COMMA>() + collector<NodeType::FUNC_F_PARAM>()) * SEVERAL},

    // FuncFParam -> BType Ident ['[' ']' {'[' Exp ']'}]
    {NodeType::FUNC_F_PARAM,
     collector<NodeType::B_TYPE>() + collector<TokenType::IDENFR>() +
         (collector<TokenType::LBRACK>() + collector<TokenType::RBRACK>() +
          (collector<TokenType::LBRACK>() + collector<NodeType::EXP>() + collector<TokenType::RBRACK>()) * SEVERAL) *
             OPTION},

    // Block -> '{' {BlockItem} '}'
    {NodeType::BLOCK,
     collector<TokenType::LBRACE>() + (collector<NodeType::BLOCK_ITEM>()) * SEVERAL + collector<TokenType::RBRACE>()},

    // BlockItem -> Decl | Stmt
    {NodeType::BLOCK_ITEM, collector<NodeType::DECL>() | collector<NodeType::STMT>()},

    // Stmt → LVal '=' Exp ';' | [Exp] ';' | Block
    // | 'if' '( Cond ')' Stmt [ 'else' Stmt ]
    // | 'while' '(' Cond ')' Stmt
    // | 'break' ';' | 'continue' ';'
    // | 'return' [Exp] ';'
    {NodeType::STMT,
     (collector<NodeType::LVAL>() + collector<TokenType::ASSIGN>() + collector<NodeType::EXP>() +
      collector<TokenType::SEMICN>()) |
         ((collector<NodeType::EXP>()) * OPTION + collector<TokenType::SEMICN>()) | (collector<NodeType::BLOCK>()) |
         (collector<TokenType::IFTK>() + collector<TokenType::LPARENT>() + collector<NodeType::COND>() +
          collector<TokenType::RPARENT>() + collector<NodeType::STMT>() +
          (collector<TokenType::ELSETK>() + collector<NodeType::STMT>()) * OPTION) |
         (collector<TokenType::WHILETK>() + collector<TokenType::LPARENT>() + collector<NodeType::COND>() +
          collector<TokenType::RPARENT>() + collector<NodeType::STMT>()) |
         (collector<TokenType::BREAKTK>() + collector<TokenType::SEMICN>()) |
         (collector<TokenType::CONTINUETK>() + collector<TokenType::SEMICN>()) |
         (collector<TokenType::RETURNTK>() + (collector<NodeType::EXP>()) * OPTION + collector<TokenType::SEMICN>())},

    // Exp -> AddExp
    {NodeType::EXP, collector<NodeType::ADD_EXP>()},

    // Cond -> LOrExp
    {NodeType::COND, collector<NodeType::LOR_EXP>()},

    // LVal -> Ident {'[' Exp ']'}
    {NodeType::LVAL,
     collector<TokenType::IDENFR>() +
         (collector<TokenType::LBRACK>() + collector<NodeType::EXP>() + collector<TokenType::RBRACK>()) * SEVERAL},

    // PrimaryExp -> '(' Exp ')' | LVal | Number
    {NodeType::PRIMARY_EXP,
     (collector<TokenType::LPARENT>() + collector<NodeType::EXP>() + collector<TokenType::RPARENT>()) |
         collector<NodeType::LVAL>() | collector<NodeType::NUMBER>()},

    // Number -> IntConst | floatConst
    {NodeType::NUMBER, collector<TokenType::INTCON>() | collector<TokenType::FLOATCON>()},

    // UnaryExp -> PrimaryExp | Ident '(' [FuncRParams] ')' | UnaryOp UnaryExp
    {NodeType::UNARY_EXP,
     collector<NodeType::PRIMARY_EXP>() |
         (collector<TokenType::IDENFR>() + collector<TokenType::LPARENT>() +
          (collector<NodeType::FUNC_R_PARAMS>()) * OPTION + collector<TokenType::RPARENT>()) |
         (collector<NodeType::UNARY_OP>() + collector<NodeType::UNARY_EXP>())},

    // UnaryOp -> '+' | '-' | '!'
    {NodeType::UNARY_OP, collector<TokenType::PLUS>() | collector<TokenType::MINU>() | collector<TokenType::NOT>()},

    // FuncRParams -> Exp {',' Exp}
    {NodeType::FUNC_R_PARAMS,
     collector<NodeType::EXP>() + (collector<TokenType::COMMA>() + collector<NodeType::EXP>()) * SEVERAL},

    // MulExp -> UnaryExp {('*' | '/' | '%') UnaryExp}
    {NodeType::MUL_EXP,
     collector<NodeType::UNARY_EXP>() +
         ((collector<TokenType::MULT>() | collector<TokenType::DIV>() | collector<TokenType::MOD>()) +
          collector<NodeType::UNARY_EXP>()) *
             SEVERAL},

    // AddExp -> MulExp {('+' | '-') MulExp}
    {NodeType::ADD_EXP,
     collector<NodeType::MUL_EXP>() +
         ((collector<TokenType::PLUS>() | collector<TokenType::MINU>()) + collector<NodeType::MUL_EXP>()) * SEVERAL},

    // RelExp -> AddExp {('<' | '>' | '<=' | '>=') AddExp}
    {NodeType::REL_EXP,
     collector<NodeType::ADD_EXP>() + ((collector<TokenType::LSS>() | collector<TokenType::GRE>() |
                                        collector<TokenType::LEQ>() | collector<TokenType::GEQ>()) +
                                       collector<NodeType::ADD_EXP>()) *
                                          SEVERAL},

    // EqExp -> RelExp {('==' | '!=') RelExp}
    {NodeType::EQ_EXP,
     collector<NodeType::REL_EXP>() +
         ((collector<TokenType::EQL>() | collector<TokenType::NEQ>()) + collector<NodeType::REL_EXP>()) * SEVERAL},

    // LAndExp -> EqExp {'&&' EqExp}
    {NodeType::LAND_EXP,
     collector<NodeType::EQ_EXP>() + (collector<TokenType::AND>() + collector<NodeType::EQ_EXP>()) * SEVERAL},

    // LOrExp -> LAndExp {'||' LAndExp}
    {NodeType::LOR_EXP,
     collector<NodeType::LAND_EXP>() + (collector<TokenType::OR>() + collector<NodeType::LAND_EXP>()) * SEVERAL},

    // ConstExp -> AddExp
    {NodeType::CONST_EXP, collector<NodeType::ADD_EXP>()},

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
                return std::move(res);
            }
        }
    };
}

}  // namespace frontend::grammar
