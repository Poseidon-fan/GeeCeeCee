#ifndef GEECEECEE_CONFIG_HPP
#define GEECEECEE_CONFIG_HPP
#include <stdexcept>
#include <string>

struct Config {
    std::string input_path;
    std::string output_path;
    bool assembly;
    bool llvm_ir;
    int opt_level;

    std::string asm_path() const { return output_path + ".s"; }
    std::string asm_not_allocated_path() const { return output_path + "_no_allocated.s"; }
    std::string llvm_ir_path() const { return output_path + ".old.ll"; }
    std::string optimized_llvm_ir_path() const { return output_path + ".ll"; }

    explicit Config() {
        input_path = "testcase.sysy";
        output_path = "testcase";
        assembly = true;
        llvm_ir = true;
        opt_level = 0;
    }

    explicit Config(int argc, char **argv) : Config() {
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "-S") {
                assembly = true;
            } else if (arg == "-emit-llvm") {
                llvm_ir = true;
            } else if (arg == "-o" && i + 1 < argc) {
                output_path = argv[++i];
            } else if (arg.substr(0, 1) != "-") {
                input_path = arg;
            } else {
                // TODO parse opt_level
                // throw std::runtime_error("Unknown option: " + arg);
            }
        }
    }
};

#endif  // GEECEECEE_CONFIG_HPP
