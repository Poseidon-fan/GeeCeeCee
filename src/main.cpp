#include "frontend/parser.hpp"
const std::string test_text = R"(
int a = 0;
int func() {
    return 0;
}
)";

int main() {
    frontend::lexer::Lexer lexer(test_text);
    auto parser = frontend::parser::Parser(&lexer);
    auto res = parser.parse();
    auto comp_unit = std::move(std::get<frontend::ast::ASTNodePtr>(res));
    std::cout << comp_unit->print_tree() << std::endl;

    return 0;
}