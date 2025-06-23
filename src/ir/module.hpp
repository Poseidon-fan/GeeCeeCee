#ifndef GEECEECEE_IR_MODULE_HPP
#define GEECEECEE_IR_MODULE_HPP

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
        for (const auto &func : functions) {
            str += func->to_string() + "\n";
        }
        return str;
    };

private:
    std::vector<std::shared_ptr<Function>> functions;
    std::vector<std::shared_ptr<GlobalVariable>> global_variables;
};
}  // namespace ir

#endif
