// #include <memory>
// #include <optional>
// #include <unordered_set>
// #include <vector>

// #include "ir/instruction.hpp"
// #include "ir/support.hpp"
// #include "ir/value.hpp"
// #include "opt/opt_util.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
// using SCEVExpr = ir::opt_support::SCEVExpr;
// using SCEVType = SCEVExpr::SCEVType;
// using SCEVInfo = ir::opt_support::SCEVInfo;

// static SCEVInfo *scev_info;
// static std::unordered_set<std::shared_ptr<ir::Instruction>> visited;

// static std::optional<std::shared_ptr<ir::opt_support::LoopInfo>> find_in_loop_header(
//     std::shared_ptr<ir::Function> func, std::shared_ptr<ir::BasicBlock> block);
// static void basic_induce_var_analysis(std::shared_ptr<ir::Phi> phi,
//                                       std::optional<std::shared_ptr<ir::opt_support::LoopInfo>> loop);
// static void general_induce_var_analysis(std::shared_ptr<ir::Instruction> inst);

void ScalarEvolution::run(ir::Module *module) {
    // scev_info = &module->opt_info.scev_info;
    // visited.clear();
    // for (const auto &func : module->get_functions_ref()) {
    //     for (const auto &block : func->get_basic_blocks_ref()) {
    //         auto loop = find_in_loop_header(func, block);
    //         for (const auto &inst : block->get_instructions_ref()) {
    //             if (auto phi = std::dynamic_pointer_cast<ir::Phi>(inst); phi && phi->get_operands_ref().size() == 2)
    //             {
    //                 basic_induce_var_analysis(phi, loop);
    //             }
    //         }
    //     }

    //     for (const auto &block : func->get_basic_blocks_ref()) {
    //         for (const auto &inst : block->get_instructions_ref()) {
    //             general_induce_var_analysis(inst);
    //         }
    //     }
    // }
}

// static std::optional<std::shared_ptr<ir::opt_support::LoopInfo>> find_in_loop_header(
//     std::shared_ptr<ir::Function> func, std::shared_ptr<ir::BasicBlock> block) {
//     for (const auto &loop : func->opt_info.loop_forest) {
//         if (loop->header == block) return loop;
//     }
//     return std::nullopt;
// }

// static std::shared_ptr<ir::Value> get_initial(std::shared_ptr<ir::Phi> phi,
//                                               std::optional<std::shared_ptr<ir::opt_support::LoopInfo>> loop) {
//     if (!loop.has_value()) return phi->get_operands_ref()[0];
//     return util::get_phi_value(phi, loop.value()->pre_header);
// }

// static std::shared_ptr<ir::Value> get_next(std::shared_ptr<ir::Phi> phi,
//                                            std::optional<std::shared_ptr<ir::opt_support::LoopInfo>> loop) {
//     if (!loop.has_value()) return phi->get_operands_ref()[1];
//     assert(loop.value()->latches.size() == 1);
//     return util::get_phi_value(phi, *loop.value()->latches.begin());
// }

// static std::optional<std::unique_ptr<SCEVExpr>> fold_add(std::unique_ptr<SCEVExpr> &lhs,
//                                                          std::unique_ptr<SCEVExpr> &rhs) {}

// static std::optional<std::unique_ptr<SCEVExpr>> fold_mul(std::unique_ptr<SCEVExpr> &lhs,
//                                                          std::unique_ptr<SCEVExpr> &rhs) {}

// static void basic_induce_var_analysis(std::shared_ptr<ir::Phi> phi,
//                                       std::optional<std::shared_ptr<ir::opt_support::LoopInfo>> loop) {
//     if (visited.count(phi)) return;
//     visited.insert(phi);
//     auto initial = get_initial(phi, loop);
//     auto next = get_next(phi, loop);

//     auto next_add_inst = std::dynamic_pointer_cast<ir::Add>(next);
//     if (!next_add_inst) return;

//     auto op1 = next_add_inst->get_operands_ref()[0];
//     auto op2 = next_add_inst->get_operands_ref()[1];
//     if (op1 == phi || op2 == phi) {
//         auto c = op1 == phi ? op2 : op1;
//         if (!std::dynamic_pointer_cast<ir::ConstantInt>(c)) return;
//         auto init_expr = scev_info->query(initial);
//         auto inc_expr = scev_info->query(c);
//         if (init_expr.has_value() && inc_expr.has_value()) {
//             std::vector<std::unique_ptr<SCEVExpr>> operands;
//             operands.push_back(init_expr.value());
//             operands.push_back(inc_expr.value());
//             auto new_expr = std::make_unique<SCEVExpr>(SCEVType::ADD_REC, std::move(operands), loop.value());
//             scev_info->add_expr(phi, std::move(new_expr));
//         }
//     }
// }

// static void general_induce_var_analysis(std::shared_ptr<ir::Instruction> inst) {
//     if (auto add = std::dynamic_pointer_cast<ir::Add>(inst)) {
//         auto lhs = scev_info->query(add->get_operands_ref()[0]);
//         auto rhs = scev_info->query(add->get_operands_ref()[1]);
//         if (lhs.has_value() && rhs.has_value()) {
//             auto lhs_val = lhs.value(), rhs_val = rhs.value();
//             if (auto l_loop = lhs_val.get()->loop.lock(), r_loop = rhs_val.get()->loop.lock();
//                 l_loop && r_loop && l_loop != r_loop)
//                 return;
//             auto expr = fold_add(lhs_val, rhs_val);
//             if (expr.has_value()) scev_info->add_expr(inst, std::move(expr.value()));

//         } else if (auto mul = std::dynamic_pointer_cast<ir::Mul>(inst)) {
//             auto lhs = scev_info->query(mul->get_operands_ref()[0]);
//             auto rhs = scev_info->query(mul->get_operands_ref()[1]);
//             if (lhs.has_value() && rhs.has_value()) {
//                 auto expr = fold_mul(lhs.value(), rhs.value());
//                 if (expr.has_value()) scev_info->add_expr(inst, std::move(expr.value()));
//             }
//         }
//     }
// }
}  // namespace opt::pass
