#include "ir/module.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
void fold_cal_inst(ir::Module *module);

void ConstFold::run(ir::Module *module) { fold_cal_inst(module); }

void fold_cal_inst(ir::Module *module) {}

}  // namespace opt::pass
