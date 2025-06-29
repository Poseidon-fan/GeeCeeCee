#ifndef GEECEECEE_IR_MODULE_HPP
#define GEECEECEE_IR_MODULE_HPP

#include <cassert>
#include <cstddef>
#include <list>
#include <memory>
#include <vector>

#include "value.hpp"
namespace ir {
class Module {
public:
    void add_function(std::shared_ptr<Function> func) { functions.push_back(func); }

    void add_global_variables(std::list<std::shared_ptr<GlobalVariable>> gvs) {
        global_variables.insert(global_variables.end(), gvs.begin(), gvs.end());
    }
    std::string to_string() const {
        std::string str;
        for (const auto &gv : global_variables) {
            str += gv->to_string() + "\n";
        }
        str += "declare void @llvm.memset.p0.i32(i8* nocapture writeonly, i8, i32, i1 immarg)\n";
        str += "\n";
        for (const auto &func : Function::get_lib_funcs()) {
            str += "declare dso_local " + func->get_return_type()->to_string() + " " + func->get_name() + "(";
            for (size_t i = 0; i < func->get_param_types().size(); i++) {
                if (i) str += ", ";
                str += func->get_param_types()[i]->to_string();
            }
            str += ")\n";
        }
        str += "\n";
        for (const auto &func : functions) {
            str += func->to_string() + "\n";
        }
        return str;
    };

    void static_check() {
        for (const auto &func : functions) {
            for (const auto &block : func->get_basic_blocks()) {
                assert(block->get_parent_func() == func);
                for (const auto &instr : block->get_instructions()) {
                    assert(instr->get_parent_block() == block);
                }
            }
        }
    }

private:
    std::vector<std::shared_ptr<Function>> functions;
    std::vector<std::shared_ptr<GlobalVariable>> global_variables;
};
}  // namespace ir

#endif
