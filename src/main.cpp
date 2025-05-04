#include "frontend/ast.hpp"
#include "frontend/lexer.hpp"

const std::string test_text = R"(
int main main;
)";

int main() {
    frontend::lexer::Lexer lexer(test_text);
    auto gen = frontend::grammar::generator<frontend::ast_type::NodeType::CompUnit>();
    auto res = gen(&lexer);

    return 0;
}