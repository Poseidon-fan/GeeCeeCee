#include "frontend/lexer.hpp"

const std::string test_text = R"(
int main() {
    // this is a comment
    float a = 0x12p3;
    int v = fake_func(fake_var[2]);
    /*
    7a 8b 
    */ 
    return fake_func1(_a, 7);
}
)";

int main() {
    frontend::lexer::Lexer lexer(test_text);
    for (const auto &_ : lexer) {
    }
    return 0;
}