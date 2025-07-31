#ifndef GEECEECEE_LIB_HPP
#define GEECEECEE_LIB_HPP

#include <cassert>
#include <fstream>
#include <iostream>
#include <sstream>

#include "backend/opt/calculate_opt.hpp"
#include "backend/riscv/rv_peephole.hpp"
#include "backend/riscv/rv_reg_allocator.hpp"
#include "backend/riscv/rv_reordering.hpp"
#include "backend/riscv/rv_translator.hpp"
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
    opt::pass::GlobalScalarLocalization().run(module);

    opt::pass::Mem2Reg().run(module);
    // opt::pass::CallGraphAnalyzation().run(module);
    // opt::pass::PureFunctionAnalysis().run(module);
    // opt::pass::SideEffectAnalyzation().run(module);
    // opt::pass::DeadCodeElimination().run(module);
    // opt::pass::FunctionInlining().run(module);
    // opt::pass::ConstArrayFold().run(module);
    // opt::pass::ConstFold().run(module);
    // opt::pass::TailRecursionElimination().run(module);
    // opt::pass::SparseConditionalConstantPropagation().run(module);
    //
    // opt::pass::RemoveUnreachableInstructions().run(module);
    // opt::pass::ControlFlowGraphAnalyzation().run(module);
    // opt::pass::RemoveUnreachableBasicBlocks().run(module);
    // opt::pass::DominanceAnalyzation().run(module);
    // opt::pass::LoopAnalyzation().run(module);
    // opt::pass::LoopSimplification().run(module);
    // opt::pass::ControlFlowGraphAnalyzation().run(module);
    // opt::pass::DominanceAnalyzation().run(module);
    // opt::pass::LoopAnalyzation().run(module);
    // opt::pass::GlobalCodeMotion().run(module);
    // opt::pass::GlobalValueNumbering().run(module);
    // opt::pass::LoopClosedSSA().run(module);
    // opt::pass::AliasAnalyzation().run(module);
    // opt::pass::LoopInvariantCodeMotion().run(module);

    // Simplified loop check
    // for (const auto &fun_ptr : module->get_functions_ref()) {
    //     auto &fun = *fun_ptr;
    //     for (const auto &loop_ptr : fun.opt_info.loop_forest) {
    //         auto &loop = *loop_ptr;
    //         assert(loop.pre_header != nullptr);
    //         assert(loop.enterings.size() == 1);
    //         assert(loop.latches.size() == 1);
    //         for (auto &exit : loop.exits) {
    //             assert(loop.header->opt_info.dominates(exit));
    //         }
    //     }
    // }

    // opt::pass::LoopClosedSSA().run(module);
    // opt::pass::AliasAnalyzation().run(module);
    // opt::pass::LoopInvariantCodeMotion().run(module);
    // opt::pass::InductionVariableAnalyzation().run(module);
    // opt::pass::LoopStrengthReduction().run(module);
    //
    // opt::pass::ScalarEvolutionAnalyzation().run(module);
    // opt::pass::TripCountAnalyzation().run(module);
    // opt::pass::InductionVariableReplacement().run(module);

    if (config.llvm_ir) {
        std::ofstream file(config.optimized_llvm_ir_path());
        file << module->to_string();
    }

    opt::pass::RemovePhi().run(module);

    if (config.llvm_ir) {
        std::ofstream file(config.llvm_ir_after_remove_phi_path());
        file << module->to_string();
    }

    // RISC-V backend translation and code generation
    if (config.assembly) {
        logger::INFO("Starting RISC-V backend translation...");
        // Translate IR to RISC-V
        auto *rv_module = backend::riscv::RVTranslator::translate(module);
        logger::INFO("RISC-V translation completed");

        // logger::INFO("Generating assembly output(after translate)...");
        // std::ofstream asm_after_translate_file(config.asm_after_translate_path());
        // asm_after_translate_file << rv_module->emit();
        // asm_after_translate_file.close();
        // logger::INFO("Assembly output(after translate) written to ", config.asm_after_translate_path());

        // logger::INFO("Starting calculate opt...");
        // backend::opt::CalculateOpt::run_before_ra(rv_module);
        // logger::INFO("Calculate opt completed...");

        logger::INFO("Starting reordering...");
        backend::riscv::ReOrdering reordering(rv_module);
        reordering.run();
        logger::INFO("Reordering completed...");

        // logger::INFO("Generating assembly output(after reorder)...");
        // std::ofstream asm_after_reorder_file(config.asm_after_reorder_path());
        // asm_after_reorder_file << rv_module->emit();
        // asm_after_reorder_file.close();
        // logger::INFO("Assembly output(after reorder) written to ", config.asm_after_reorder_path());

        logger::INFO("Starting data flow peephole...");
        backend::riscv::PeepHole peephole(rv_module);
        peephole.data_flow_run();
        logger::INFO("Data flow peephole completed...");

        // logger::INFO("Generating assembly output(not allocated)...");
        // std::ofstream asm_not_allocated_file(config.asm_not_allocated_path());
        // asm_not_allocated_file << rv_module->emit();
        // asm_not_allocated_file.close();
        // logger::INFO("Assembly output(not allocated) written to ", config.asm_not_allocated_path());

        logger::INFO("Starting register allocation...");
        backend::riscv::RVRegAllocator allocator;
        allocator.allocate(*rv_module);
        logger::INFO("Register allocation completed");

        logger::INFO("Starting final peephole...");
        peephole.run();
        logger::INFO("Final peephole completed...");

        // Generate and write assembly output
        logger::INFO("Generating assembly output...");
        std::ofstream asm_file(config.asm_path());
        asm_file << rv_module->emit();
        asm_file.close();
        logger::INFO("Assembly output written to ", config.asm_path());
    }

    delete module;
    return 0;
}

#endif
