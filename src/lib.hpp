#ifndef GEECEECEE_LIB_HPP
#define GEECEECEE_LIB_HPP

#include <fstream>
#include <iostream>
#include <sstream>

#include "config.hpp"
#include "frontend/lexer.hpp"
#include "frontend/parser.hpp"
#include "frontend/visitor.hpp"
#include "ir/mod.hpp"
#include "log.hpp"
#include "opt/pass.hpp"

inline int run(const Config &config) {
    logger::set_log_level(logger::LogLevel::INFO);  // TODO(Xingkun) make this inside Config
    // read input file content
    std::ifstream file(config.input_path);
    if (!file.is_open()) {
        std::cerr << "error: could not open file " << config.input_path << std::endl;
        return 1;
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string source_code = buffer.str();
#ifdef ENABLE_LOG
    auto path = logger::log_to_file("source_code.txt", source_code);
    logger::INFO("source code is saved to ", path);
#endif

    frontend::lexer::Lexer lexer(source_code);
    auto parser = frontend::parser::Parser(&lexer);
    auto ast = parser.parse();
    auto comp_unit = std::move(std::get<frontend::ast::ASTNodePtr>(ast));

    auto *module = new ir::Module();

    frontend::visitor::Visitor visitor(module);
    visitor.visit(comp_unit);

    if (config.llvm_ir) {
        std::ofstream file(config.llvm_ir_path());
        file << module->to_string();
    }

    opt::pass::RemoveUnreachableInstructions().run(module);
    opt::pass::ControlFlowGraphAnalyzation().run(module);
    opt::pass::RemoveUnreachableBasicBlocks().run(module);
    opt::pass::DominanceAnalyzation().run(module);
    opt::pass::ConstFold().run(module);
    opt::pass::Mem2Reg().run(module);
    opt::pass::DeadCodeElimination().run(module);
    //    opt::pass::FunctionInlining().run(module);

    if (config.llvm_ir) {
        std::ofstream file(config.optimized_llvm_ir_path());
        file << module->to_string();
    }

    delete module;
    return 0;
}

#endif
