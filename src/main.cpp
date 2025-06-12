#include "frontend/parser.hpp"
const std::string test_text = R"(
int main main;
)";

int main() {
    logger::enable_ansi_colors();
    frontend::lexer::Lexer lexer(test_text);
    auto parser = frontend::parser::Parser(&lexer);
    auto res = parser.parse();

    return 0;
}