#include "backend/opt/cfg_opt/block_inline.hpp"

namespace backend::opt::cfg_opt {

void BlockInline::run(backend::riscv::RVModule *module) {
    // TODO: 运行块内联
}

bool BlockInline::pre_simplify(backend::riscv::RVFunction *func) {
    // TODO: 预简化
    return false;
}

bool BlockInline::remove_unused_labels(backend::riscv::RVFunction *func) {
    // TODO: 删除未使用的标签
    return false;
}

bool BlockInline::block_inline(backend::riscv::RVFunction *function) {
    // TODO: 块内联
    return false;
}

}  // namespace backend::opt::cfg_opt
