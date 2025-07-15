#include "rv_global_var.hpp"

#include <cstring>
#include <utility>

namespace {
// Helper to print constants
void print_constant(ir::Constant *constant, std::string &out) {
    if (auto fp_val = dynamic_cast<ir::ConstantFloat *>(constant)) {
        float f_val = fp_val->get_val();
        int i_val;
        std::memcpy(&i_val, &f_val, sizeof(int));
        out += "\t.word\t" + std::to_string(i_val) + "\n";
    } else if (auto int_val = dynamic_cast<ir::ConstantInt *>(constant)) {
        out += "\t.word\t" + std::to_string(int_val->get_val()) + "\n";
    } else if (auto arr_val = dynamic_cast<ir::ConstantArray *>(constant)) {
        for (const auto &elem : arr_val->get_vals()) {
            print_constant(dynamic_cast<ir::Constant *>(elem.get()), out);
        }
    }
}
}  // anonymous namespace

namespace backend::riscv {

RVGlobalVar::RVGlobalVar(ir::GlobalVariable *gv) : gv(gv) {}

RVGlobalVar::~RVGlobalVar() {
    // 假设gv的生命周期由外部管理，这里不delete
    // 如果需要delete，请将此处改为 delete gv;
}

std::string RVGlobalVar::printAsm() const {
    std::string ret;
    std::string var_name = gv->get_name();

    // 移除LLVM IR中的@符号，转换为有效的RISC-V符号名
    if (!var_name.empty() && var_name[0] == '@') {
        var_name = var_name.substr(1);
    }

    ret += ".globl " + var_name + "\n";
    ret += var_name + ":\n";

    auto init = gv->get_init_value();
    if (init) {
        if (auto zero_init = dynamic_cast<ir::ZeroInitializer *>(init.get())) {
            // Get size from type
            auto ptr_type = dynamic_cast<ir::PointerType *>(gv->get_type().get());
            int size_in_bits = ptr_type->get_reference_type()->bits_num();
            int size_in_bytes = (size_in_bits + 7) / 8;
            ret += "\t.zero\t" + std::to_string(size_in_bytes) + "\n";
        } else {
            print_constant(init.get(), ret);
        }
    } else {
        // No initializer means zero-initialized
        auto ptr_type = dynamic_cast<ir::PointerType *>(gv->get_type().get());
        int size_in_bits = ptr_type->get_reference_type()->bits_num();
        int size_in_bytes = (size_in_bits + 7) / 8;
        ret += "\t.zero\t" + std::to_string(size_in_bytes) + "\n";
    }
    return ret;
}

bool RVGlobalVar::is_zero_initialized() const {
    auto init = gv->get_init_value();
    if (!init) return true;
    return dynamic_cast<ir::ZeroInitializer *>(init.get()) != nullptr;
}

}  // namespace backend::riscv
