#include "frontend/parser.hpp"
#include "frontend/visitor.hpp"
#include "ir/module.hpp"
#include "log.hpp"

int main(int argc, char *argv[]) {
    std::string filename;
    if (argc == 1) {
        filename = "testcase.sy";
    } else if (argc == 2) {
        filename = argv[1];
    } else {
        std::cerr << "error: too many arguments" << std::endl;
        return 1;
    }

    std::ifstream file(filename);

    if (!file.is_open()) {
        std::cerr << "error: could not open file " << filename << std::endl;
        return 1;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string source_code = buffer.str();

    logger::set_log_level(logger::LogLevel::INFO);
    frontend::lexer::Lexer lexer(source_code);
    auto parser = frontend::parser::Parser(&lexer);
    auto res = parser.parse();
    auto comp_unit = std::move(std::get<frontend::ast::ASTNodePtr>(res));
    auto *module = new ir::Module();
    frontend::visitor::Visitor visitor(module);
    visitor.visit(comp_unit);
    delete module;

    return 0;
}
