#include "rv_global_var.hpp"
#include <cstring>
#include <utility>

namespace {
// Helper to print constants
void print_constant(ir::Constant* constant, std::string& out) {
    if (auto fp_val = dynamic_cast<ir::ConstantFloat*>(constant)) {
        float f_val = fp_val->get_val();
        int i_val;
        std::memcpy(&i_val, &f_val, sizeof(int));
        out += "\t.word\t" + std::to_string(i_val) + "\n";
    } else if (auto int_val = dynamic_cast<ir::ConstantInt*>(constant)) {
        out += "\t.word\t" + std::to_string(int_val->get_val()) + "\n";
    } else if (auto arr_val = dynamic_cast<ir::ConstantArray*>(constant)) {
        for (const auto& elem : arr_val->get_vals()) { // todo:check
            print_constant(dynamic_cast<ir::Constant*>(elem.get()), out);
        }
    }
}
} // anonymous namespace

namespace backend::riscv {

RVGlobalVar::Ptr RVGlobalVar::create(ir::GlobalVariable* gv) {
    return Ptr(new RVGlobalVar(gv));
}

RVGlobalVar::RVGlobalVar(ir::GlobalVariable* gv) : gv(gv) {}

std::string RVGlobalVar::printAsm() const {
    std::string ret;
    ret += ".globl " + gv->get_name() + "\n";
    ret += gv->get_name() + ":\n";

    if (!gv->get_operands_ref().empty()) {
        auto init = dynamic_cast<ir::Constant*>(gv->get_operand(0));
        if (auto zore_init = dynamic_cast<ir::ZoreInitializer*>(init)) {
            // Get size from type
            auto ptr_type = dynamic_cast<ir::PointerType*>(gv->get_type());
            auto size = ptr_type->get_element_type()->get_size();
            ret += "\t.zero\t" + std::to_string(size) + "\n";
        } else {
            print_constant(init, ret);
        }
    }
    return ret;
}

bool RVGlobalVar::is_zero_initialized() const {
    if (gv->get_operands_ref().empty()) return true;
    return dynamic_cast<ir::ZoreInitializer*>(gv->get_operand(0)) != nullptr;
}

} // namespace backend::riscv 