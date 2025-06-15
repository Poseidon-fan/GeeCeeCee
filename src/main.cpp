#include "frontend/parser.hpp"
#include "log.hpp"
const std::string test_text = R"(
int ifWhile() {
  int a;
  a = 0;
  int b;
  b = 3;
  if (a == 5) {
    while(b == 2){
      b = b + 2;
    }
    b = b + 25;
  }
  else 
    while (a < 5) {
      b = b * 2;
      a = a + 1;
    }
  return (b);
} 


int test(){
  return (ifWhile());
}

)";

int main() {
    logger::set_log_level(logger::LogLevel::DEBUG);
    frontend::lexer::Lexer lexer(test_text);
    auto parser = frontend::parser::Parser(&lexer);
    auto res = parser.parse();
    // auto comp_unit = std::move(std::get<frontend::ast::ASTNodePtr>(res));
    // std::cout << comp_unit->print_tree() << std::endl;

    return 0;
}