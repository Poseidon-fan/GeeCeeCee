#include <cassert>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/module.hpp"
#include "ir/type.hpp"
#include "ir/value.hpp"
#include "log.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {
static bool modified = false;
void fold_cal_inst(ir::Module *module);
void optimize_power_of_2_mod(ir::Module *module);
void optimize_arithmetic_distribution(ir::Module *module);
void optimize_strength_reduction(ir::Module *module);
void optimize_constant_sub_add_patterns(ir::Module *module);
void optimize_mul_div_patterns(ir::Module *module);
void optimize_constant_chain_folding(ir::Module *module);
std::shared_ptr<ir::Value> simplify_inst(std::shared_ptr<ir::Instruction> inst);

bool ConstFold::run(ir::Module *module) {
    logger::INFO("Running ConstFold...");
    bool any_modified = false;
    do {
        modified = false;
        fold_cal_inst(module);
        optimize_power_of_2_mod(module);
        optimize_arithmetic_distribution(module);
        optimize_constant_sub_add_patterns(module);
        optimize_mul_div_patterns(module);
        optimize_constant_chain_folding(module);
        // optimize_strength_reduction(module);  // 后端已有更好的优化
        any_modified |= modified;
    } while (modified);
    // util::static_check(module);
    return any_modified;
}

void fold_cal_inst(ir::Module *module) {
    module->for_each_func([](auto &&function) {
        function->for_each_block([](auto &&basic_block) {
            auto &instructions = basic_block->get_instructions_ref();
            for (auto it = instructions.begin(); it != instructions.end();) {
                auto inst = *it;
                auto new_val = simplify_inst(inst);
                if (new_val != inst) {
                    modified = true;
                    it = util::substitute(inst, new_val);
                } else {
                    ++it;
                }
            }
        });
    });
}

// helper function to make binary instruction constant fold(two operands are both constant)
std::optional<std::shared_ptr<ir::Constant>> try_fold_binary_constant(std::shared_ptr<ir::Instruction> inst,
                                                                      std::shared_ptr<ir::Value> left,
                                                                      std::shared_ptr<ir::Value> right) {
    // TODO(Xingkun): Is it necessary to fold AND, XOR, etc.?
    auto left_const = std::dynamic_pointer_cast<ir::Constant>(left);
    auto right_const = std::dynamic_pointer_cast<ir::Constant>(right);
    if (!left_const || !right_const) {
        return std::nullopt;
    }

    // clang-format off
    switch (inst->get_ins_type()) {
        case ir::Instruction::InstructionType::ADD:
        case ir::Instruction::InstructionType::FADD: return *left_const + *right_const;
        case ir::Instruction::InstructionType::SUB:
        case ir::Instruction::InstructionType::FSUB: return *left_const - *right_const;
        case ir::Instruction::InstructionType::MUL:
        case ir::Instruction::InstructionType::FMUL: return *left_const * *right_const;
        case ir::Instruction::InstructionType::SDIV:
        case ir::Instruction::InstructionType::FDIV: return *left_const / *right_const;
        case ir::Instruction::InstructionType::SREM:
        case ir::Instruction::InstructionType::FREM: return *left_const % *right_const;
        case ir::Instruction::InstructionType::AND: {
            auto left_int = std::dynamic_pointer_cast<ir::ConstantInt>(left_const);
            auto right_int = std::dynamic_pointer_cast<ir::ConstantInt>(right_const);
            if (left_int && right_int) {
                return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), left_int->get_val() & right_int->get_val());
            }
            return std::nullopt;
        }
        case ir::Instruction::InstructionType::OR: {
            auto left_int = std::dynamic_pointer_cast<ir::ConstantInt>(left_const);
            auto right_int = std::dynamic_pointer_cast<ir::ConstantInt>(right_const);
            if (left_int && right_int) {
                return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), left_int->get_val() | right_int->get_val());
            }
            return std::nullopt;
        }
        case ir::Instruction::InstructionType::XOR: {
            auto left_int = std::dynamic_pointer_cast<ir::ConstantInt>(left_const);
            auto right_int = std::dynamic_pointer_cast<ir::ConstantInt>(right_const);
            if (left_int && right_int) {
                return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), left_int->get_val() ^ right_int->get_val());
            }
            return std::nullopt;
        }
        case ir::Instruction::InstructionType::ICMP: {
            auto left_int = std::dynamic_pointer_cast<ir::ConstantInt>(left_const);
            auto right_int = std::dynamic_pointer_cast<ir::ConstantInt>(right_const);
            auto icmp_inst = std::dynamic_pointer_cast<ir::ICmp>(inst);
            switch (icmp_inst->get_cmp_type()) {
                case ir::ICmp::ICmpType::EQ: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_int == *right_int);
                case ir::ICmp::ICmpType::NE: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_int != *right_int);
                case ir::ICmp::ICmpType::SGT:
                case ir::ICmp::ICmpType::UGT: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_int > *right_int);
                case ir::ICmp::ICmpType::SGE:
                case ir::ICmp::ICmpType::UGE: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_int >= *right_int);
                case ir::ICmp::ICmpType::SLT:
                case ir::ICmp::ICmpType::ULT: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_int < *right_int);
                case ir::ICmp::ICmpType::SLE:
                case ir::ICmp::ICmpType::ULE: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_int <= *right_int);
                default: __builtin_unreachable();
            }
        }
        case ir::Instruction::InstructionType::FCMP: {
            auto left_float = std::dynamic_pointer_cast<ir::ConstantFloat>(left_const);
            auto right_float = std::dynamic_pointer_cast<ir::ConstantFloat>(right_const);
            auto fcmp_inst = std::dynamic_pointer_cast<ir::FCmp>(inst);
            switch (fcmp_inst->get_cmp_type()) {
                case ir::FCmp::FCmpType::OEQ:
                case ir::FCmp::FCmpType::UEQ: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_float == *right_float);
                case ir::FCmp::FCmpType::OGT:
                case ir::FCmp::FCmpType::UGT: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_float > *right_float);
                case ir::FCmp::FCmpType::OGE:
                case ir::FCmp::FCmpType::UGE: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_float >= *right_float);
                case ir::FCmp::FCmpType::OLT:
                case ir::FCmp::FCmpType::ULT: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_float < *right_float);
                case ir::FCmp::FCmpType::OLE:
                case ir::FCmp::FCmpType::ULE: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_float <= *right_float);
                case ir::FCmp::FCmpType::ONE:
                case ir::FCmp::FCmpType::UNE: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_float != *right_float);
                case ir::FCmp::FCmpType::ORD:
                case ir::FCmp::FCmpType::UNO: return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), *left_float != *right_float);
                default: __builtin_unreachable();
            }
        }

        default: return std::nullopt;
    }
    // clang-format on
}

// clang-format off
static const std::unordered_map<ir::Instruction::InstructionType, std::vector<std::function<std::optional<std::shared_ptr<ir::Value>>(std::shared_ptr<ir::Value>, std::shared_ptr<ir::Value>)>>> BINARY_INST_SIMPLIFY_PRINCIPLES = {
    // Add
    {ir::Instruction::InstructionType::ADD, {
        // a + 0 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(left); const_int && const_int->get_val() == 0) return right;
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == 0) return left;
            return std::nullopt;
        },
        // a + (const - a) = const
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto sub_inst = std::dynamic_pointer_cast<ir::Sub>(right)) {
                auto right_lhs = sub_inst->get_operands_ref()[0];
                auto right_rhs = sub_inst->get_operands_ref()[1];
                if (std::dynamic_pointer_cast<ir::Constant>(right_lhs) && right_lhs == left) return right_rhs;
            }
            if (auto sub_inst = std::dynamic_pointer_cast<ir::Sub>(left)) {
                auto left_lhs = sub_inst->get_operands_ref()[0];
                auto left_rhs = sub_inst->get_operands_ref()[1];
                if (std::dynamic_pointer_cast<ir::Constant>(left_lhs) && left_lhs == right) return left_rhs;
            }
            return std::nullopt;
        },
        // (x - C) + C = x   C + (x - C) = x
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            auto sub = std::dynamic_pointer_cast<ir::Sub>(left);
            auto c   = std::dynamic_pointer_cast<ir::ConstantInt>(right);
            if (sub && c) {
                auto sL = sub->get_operands_ref()[0];
                auto sR = sub->get_operands_ref()[1];
                if (auto k = std::dynamic_pointer_cast<ir::ConstantInt>(sR);
                    k && k->get_val() == c->get_val())
                    return sL;
            }
            sub = std::dynamic_pointer_cast<ir::Sub>(right);
            c   = std::dynamic_pointer_cast<ir::ConstantInt>(left);
            if (sub && c) {
                auto sL = sub->get_operands_ref()[0];
                auto sR = sub->get_operands_ref()[1];
                if (auto k = std::dynamic_pointer_cast<ir::ConstantInt>(sR);
                    k && k->get_val() == c->get_val())
                    return sL;
            }
            return std::nullopt;
        },

    }},
    // FAdd
    {ir::Instruction::InstructionType::FADD, {
        // a + 0.0 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(left); const_float && const_float->get_val() == 0.0) return right;
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(right); const_float && const_float->get_val() == 0.0) return left;
            return std::nullopt;
        },
        // a + (const - a) = const
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto sub_inst = std::dynamic_pointer_cast<ir::FSub>(right)) {
                auto right_lhs = sub_inst->get_operands_ref()[0];
                auto right_rhs = sub_inst->get_operands_ref()[1];
                if (std::dynamic_pointer_cast<ir::ConstantFloat>(right_lhs) && right_lhs == left) return right_rhs;
            }
            if (auto sub_inst = std::dynamic_pointer_cast<ir::FSub>(left)) {
                auto left_lhs = sub_inst->get_operands_ref()[0];
                auto left_rhs = sub_inst->get_operands_ref()[1];
                if (std::dynamic_pointer_cast<ir::ConstantFloat>(left_lhs) && left_lhs == right) return left_rhs;
            }
            return std::nullopt;
        }
    }},
    // Sub
    {ir::Instruction::InstructionType::SUB, {
        // a - 0 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == 0) return left;
            return std::nullopt;
        },
        // a - a = 0
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (left == right) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            return std::nullopt;
        },
        // (x + C) - C = x   (C + x) - C = x
    [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            auto add = std::dynamic_pointer_cast<ir::Add>(left);
            auto c   = std::dynamic_pointer_cast<ir::ConstantInt>(right);
            if (add && c) {
                auto aL = add->get_operands_ref()[0];
                auto aR = add->get_operands_ref()[1];
                if (auto k = std::dynamic_pointer_cast<ir::ConstantInt>(aR);
                    k && k->get_val() == c->get_val())
                    return aL;
                if (auto k = std::dynamic_pointer_cast<ir::ConstantInt>(aL);
                    k && k->get_val() == c->get_val())
                    return aR;
            }
            return std::nullopt;
        },

    }},
    // FSub
    {ir::Instruction::InstructionType::FSUB, {
        // a - 0.0 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(right); const_float && const_float->get_val() == 0.0) return left;
            return std::nullopt;
        },
        // a - a = 0
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (left == right) return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), 0.0F);
            return std::nullopt;
        }
    }},
    // Mul
    {ir::Instruction::InstructionType::MUL, {
        // a * 0 = 0
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(left); const_int && const_int->get_val() == 0) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == 0) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            return std::nullopt;
        },
        // a * 1 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(left); const_int && const_int->get_val() == 1) return right;
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == 1) return left;
            return std::nullopt;
        }
    }},
    // FMul
    {ir::Instruction::InstructionType::FMUL, {
        // a * 0.0 = 0.0
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(left); const_float && const_float->get_val() == 0.0) return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), 0.0F);
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(right); const_float && const_float->get_val() == 0.0) return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), 0.0F);
            return std::nullopt;
        },
        // a * 1.0 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(left); const_float && const_float->get_val() == 1.0) return right;
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(right); const_float && const_float->get_val() == 1.0) return left;
            return std::nullopt;
        }
    }},
    // SDiv
    {ir::Instruction::InstructionType::SDIV, {
        // a / 1 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == 1) return left;
            return std::nullopt;
        },
        // 0 / a = 0
        [](auto left, auto /*right*/) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(left); const_int && const_int->get_val() == 0) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            return std::nullopt;
        },
        // (x * c1) / c2 = x * (c1/c2) when c1 % c2 == 0 (handled in simplify rules for immediate patterns)
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            auto mul = std::dynamic_pointer_cast<ir::Mul>(left);
            auto c2 = std::dynamic_pointer_cast<ir::ConstantInt>(right);
            if (mul && c2 && c2->get_val() != 0) {
                auto mul_ops = mul->get_operands_ref();
                if (auto c1 = std::dynamic_pointer_cast<ir::ConstantInt>(mul_ops[1])) {
                    if (c1->get_val() % c2->get_val() == 0) {
                        int result = c1->get_val() / c2->get_val();
                        if (result == 1) return mul_ops[0]; // x * c / c = x
                        // For result != 1, let optimize_mul_div_patterns handle it
                    }
                } else if (auto c1 = std::dynamic_pointer_cast<ir::ConstantInt>(mul_ops[0])) {
                    if (c1->get_val() % c2->get_val() == 0) {
                        int result = c1->get_val() / c2->get_val();
                        if (result == 1) return mul_ops[1]; // c * x / c = x
                        // For result != 1, let optimize_mul_div_patterns handle it
                    }
                }
            }
            return std::nullopt;
        }
    }},
    // FDiv
    {ir::Instruction::InstructionType::FDIV, {
        // a / 1.0 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(right); const_float && const_float->get_val() == 1.0) return left;
            return std::nullopt;
        },
        // 0.0 / a = 0.0
        [](auto left, auto /*right*/) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(left); const_float && const_float->get_val() == 0.0) return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), 0.0F);
            return std::nullopt;
        }
    }},
    // SRem
    {ir::Instruction::InstructionType::SREM, {
        // a % a = 0
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (left == right) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            return std::nullopt;
        },
        // 0 % a = 0
        [](auto left, auto /*right*/) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(left); const_int && const_int->get_val() == 0) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            return std::nullopt;
        },
        // a % 1 = 0
        [](auto /*left*/, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == 1) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            return std::nullopt;
        }
    }},
    // And
    {ir::Instruction::InstructionType::AND, {
        // a & a = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (left == right) return left;
            return std::nullopt;
        },
        // a & 0 = 0
        [](auto /*left*/, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == 0) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            return std::nullopt;
        },
        // a & -1 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == -1) return left;
            return std::nullopt;
        }
    }},
    // Or
    {ir::Instruction::InstructionType::OR, {
        // a | a = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (left == right) return left;
            return std::nullopt;
        },
        // a | 0 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == 0) return left;
            return std::nullopt;
        },
        // a | -1 = -1
        [](auto /*left*/, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == -1) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), -1);
            return std::nullopt;
        }
    }},
    // Xor
    {ir::Instruction::InstructionType::XOR, {
        // a ^ a = 0
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (left == right) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            return std::nullopt;
        },
        // a ^ 0 = a
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == 0) return left;
            return std::nullopt;
        }
    }},
    // FRem
    {ir::Instruction::InstructionType::FREM, {
        // a % 1.0 = 0.0
        [](auto /*left*/, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(right); const_float && const_float->get_val() == 1.0) return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), 0.0F);
            return std::nullopt;
        },
        // 0.0 % a = 0.0
        [](auto left, auto /*right*/) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(left); const_float && const_float->get_val() == 0.0) return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), 0.0F);
            return std::nullopt;
        },
        // a % 1.0 = 0.0
        [](auto /*left*/, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(right); const_float && const_float->get_val() == 1.0) return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), 0.0F);
            return std::nullopt;
        }
    }}

};
// clang-format on

template <ir::Instruction::InstructionType ty>
std::shared_ptr<ir::Value> simplify_binary_inst(std::shared_ptr<ir::Instruction> inst) {
    static_assert(ty >= ir::Instruction::InstructionType::ADD && ty <= ir::Instruction::InstructionType::XOR);
    auto left = inst->get_operands_ref()[0];
    auto right = inst->get_operands_ref()[1];

    // try fold constant
    if (auto const_val = try_fold_binary_constant(inst, left, right)) {
        return const_val.value();
    }

    // principles
    for (const auto &principle : BINARY_INST_SIMPLIFY_PRINCIPLES.at(ty)) {
        auto res = principle(left, right);
        if (res.has_value()) {
            return res.value();
        }
    }
    return inst;
}

template <ir::Instruction::InstructionType ty>
std::shared_ptr<ir::Value> simplify_cmp_inst(std::shared_ptr<ir::Instruction> inst) {
    static_assert(ty == ir::Instruction::InstructionType::ICMP || ty == ir::Instruction::InstructionType::FCMP);
    auto left = inst->get_operands_ref()[0];
    auto right = inst->get_operands_ref()[1];

    // try fold constant
    if (auto const_val = try_fold_binary_constant(inst, left, right)) {
        return const_val.value();
    }

    // Enhanced comparison optimizations for a cmp a
    if (left == right) {
        if (ty == ir::Instruction::InstructionType::ICMP) {
            auto icmp_type = std::dynamic_pointer_cast<ir::ICmp>(inst)->get_cmp_type();
            switch (icmp_type) {
                case ir::ICmp::ICmpType::EQ:
                case ir::ICmp::ICmpType::SGE:
                case ir::ICmp::ICmpType::SLE:
                case ir::ICmp::ICmpType::UGE:
                case ir::ICmp::ICmpType::ULE:
                    return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), 1);
                case ir::ICmp::ICmpType::NE:
                case ir::ICmp::ICmpType::SGT:
                case ir::ICmp::ICmpType::SLT:
                case ir::ICmp::ICmpType::UGT:
                case ir::ICmp::ICmpType::ULT:
                    return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), 0);
                default:
                    break;
            }
        } else if (ty == ir::Instruction::InstructionType::FCMP) {
            auto fcmp_type = std::dynamic_pointer_cast<ir::FCmp>(inst)->get_cmp_type();
            switch (fcmp_type) {
                case ir::FCmp::FCmpType::OEQ:
                case ir::FCmp::FCmpType::UEQ:
                case ir::FCmp::FCmpType::OGE:
                case ir::FCmp::FCmpType::UGE:
                case ir::FCmp::FCmpType::OLE:
                case ir::FCmp::FCmpType::ULE:
                case ir::FCmp::FCmpType::ORD:
                    return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), 1);
                case ir::FCmp::FCmpType::ONE:
                case ir::FCmp::FCmpType::UNE:
                case ir::FCmp::FCmpType::OGT:
                case ir::FCmp::FCmpType::UGT:
                case ir::FCmp::FCmpType::OLT:
                case ir::FCmp::FCmpType::ULT:
                case ir::FCmp::FCmpType::UNO:
                    return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), 0);
                default:
                    break;
            }
        }
    }

    return inst;
}

std::shared_ptr<ir::Value> simplify_conversion_inst(std::shared_ptr<ir::Instruction> inst) {
    if (inst->get_ins_type() == ir::Instruction::InstructionType::ZEXT) {
        if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(inst->get_operands_ref()[0])) {
            return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), const_int->get_val());
        }
        return inst;
    }
    if (inst->get_ins_type() == ir::Instruction::InstructionType::FPTOSI) {
        if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(inst->get_operands_ref()[0])) {
            return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32),
                                                     static_cast<int>(const_float->get_val()));
        }
    }
    if (inst->get_ins_type() == ir::Instruction::InstructionType::SITOFP) {
        if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(inst->get_operands_ref()[0])) {
            return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), static_cast<float>(const_int->get_val()));
        }
    }
    return inst;
}

std::shared_ptr<ir::Value> simplify_inst(std::shared_ptr<ir::Instruction> inst) {
    // clang-format off
    switch (inst->get_ins_type()) {
        case ir::Instruction::InstructionType::ADD: return simplify_binary_inst<ir::Instruction::InstructionType::ADD>(inst);
        case ir::Instruction::InstructionType::SUB: return simplify_binary_inst<ir::Instruction::InstructionType::SUB>(inst);
        case ir::Instruction::InstructionType::MUL: return simplify_binary_inst<ir::Instruction::InstructionType::MUL>(inst);
        case ir::Instruction::InstructionType::SDIV: return simplify_binary_inst<ir::Instruction::InstructionType::SDIV>(inst);
        case ir::Instruction::InstructionType::SREM: return simplify_binary_inst<ir::Instruction::InstructionType::SREM>(inst);
        case ir::Instruction::InstructionType::AND: return simplify_binary_inst<ir::Instruction::InstructionType::AND>(inst);
        case ir::Instruction::InstructionType::OR: return simplify_binary_inst<ir::Instruction::InstructionType::OR>(inst);
        case ir::Instruction::InstructionType::XOR: return simplify_binary_inst<ir::Instruction::InstructionType::XOR>(inst);
        case ir::Instruction::InstructionType::FADD: return simplify_binary_inst<ir::Instruction::InstructionType::FADD>(inst);
        case ir::Instruction::InstructionType::FSUB: return simplify_binary_inst<ir::Instruction::InstructionType::FSUB>(inst);
        case ir::Instruction::InstructionType::FMUL: return simplify_binary_inst<ir::Instruction::InstructionType::FMUL>(inst);
        case ir::Instruction::InstructionType::FDIV: return simplify_binary_inst<ir::Instruction::InstructionType::FDIV>(inst);
        case ir::Instruction::InstructionType::FREM: return simplify_binary_inst<ir::Instruction::InstructionType::FREM>(inst);
        case ir::Instruction::InstructionType::ICMP: return simplify_cmp_inst<ir::Instruction::InstructionType::ICMP>(inst);
        case ir::Instruction::InstructionType::FCMP: return simplify_cmp_inst<ir::Instruction::InstructionType::FCMP>(inst);
        case ir::Instruction::InstructionType::ZEXT:
        case ir::Instruction::InstructionType::FPTOSI:
        case ir::Instruction::InstructionType::SITOFP: return simplify_conversion_inst(inst);
        default: return inst;
    }
    // clang-format on
}

// Optimize power-of-2 modulo to bitwise AND: x % 2^k => x & (2^k - 1)
void optimize_power_of_2_mod(ir::Module *module) {
    module->for_each_func([](auto &&function) {
        function->for_each_block([](auto &&basic_block) {
            auto &instructions = basic_block->get_instructions_ref();
            std::vector<std::shared_ptr<ir::Instruction>> to_remove;

            for (auto it = instructions.begin(); it != instructions.end(); ++it) {
                auto srem_inst = std::dynamic_pointer_cast<ir::SRem>(*it);
                if (!srem_inst) continue;

                auto left = srem_inst->get_operands_ref()[0];
                auto right = srem_inst->get_operands_ref()[1];

                auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right);
                if (!const_int) continue;

                int val = const_int->get_val();
                // Check if val is power of 2 (positive and has only one bit set)
                if (val > 0 && (val & (val - 1)) == 0) {
                    // Check if srem result is only used for comparison with 0
                    bool only_used_for_zero_compare = true;
                    for (auto weak_user : srem_inst->get_users_ref()) {
                        auto user = weak_user.lock();
                        if (!user) continue;

                        auto icmp_inst = std::dynamic_pointer_cast<ir::ICmp>(user);
                        if (!icmp_inst) {
                            only_used_for_zero_compare = false;
                            break;
                        }

                        // Check if comparing with 0
                        auto operands = icmp_inst->get_operands_ref();
                        bool comparing_with_zero = false;
                        for (auto op : operands) {
                            auto const_zero = std::dynamic_pointer_cast<ir::ConstantInt>(op);
                            if (const_zero && const_zero->get_val() == 0) {
                                comparing_with_zero = true;
                                break;
                            }
                        }

                        if (!comparing_with_zero || (icmp_inst->get_cmp_type() != ir::ICmp::ICmpType::EQ &&
                                                     icmp_inst->get_cmp_type() != ir::ICmp::ICmpType::NE)) {
                            only_used_for_zero_compare = false;
                            break;
                        }
                    }

                    // Only optimize if used only for == 0 or != 0 comparisons
                    if (only_used_for_zero_compare) {
                        // Create mask: 2^k - 1
                        auto mask = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), val - 1);
                        // Create AND instruction: left & mask
                        auto and_inst = ir::And::create(basic_block, left, mask, gen_local_var_name());

                        // Insert before the srem instruction
                        basic_block->add_instruction(srem_inst->node, and_inst);

                        // Replace all uses of srem with and
                        util::replace_all_uses_with(srem_inst, and_inst);

                        // Mark for removal
                        to_remove.push_back(srem_inst);
                        modified = true;
                    }
                }
            }

            // Remove dead instructions
            for (const auto &inst : to_remove) {
                util::remove_instruction(inst);
            }
        });
    });
}

// Optimize arithmetic distribution: b * a + c * a -> (b + c) * a
void optimize_arithmetic_distribution(ir::Module *module) {
    module->for_each_func([](auto &&function) {
        function->for_each_block([](auto &&basic_block) {
            auto &instructions = basic_block->get_instructions_ref();
            std::vector<std::shared_ptr<ir::Instruction>> to_remove;

            for (auto it = instructions.begin(); it != instructions.end(); ++it) {
                auto add_inst = std::dynamic_pointer_cast<ir::Add>(*it);
                auto sub_inst = std::dynamic_pointer_cast<ir::Sub>(*it);

                if (!add_inst && !sub_inst) continue;

                auto left = (*it)->get_operands_ref()[0];
                auto right = (*it)->get_operands_ref()[1];

                // Check for pattern: mul + mul or mul - mul
                auto left_mul = std::dynamic_pointer_cast<ir::Mul>(left);
                auto right_mul = std::dynamic_pointer_cast<ir::Mul>(right);

                if (!left_mul || !right_mul) continue;

                // Get operands of both multiplications
                auto left_mul_ops = left_mul->get_operands_ref();
                auto right_mul_ops = right_mul->get_operands_ref();

                // Find common factor
                std::shared_ptr<ir::Value> common_factor = nullptr;
                std::shared_ptr<ir::Value> left_coeff = nullptr;
                std::shared_ptr<ir::Value> right_coeff = nullptr;

                // Check all combinations for common factor
                if (left_mul_ops[0] == right_mul_ops[0]) {
                    common_factor = left_mul_ops[0];
                    left_coeff = left_mul_ops[1];
                    right_coeff = right_mul_ops[1];
                } else if (left_mul_ops[0] == right_mul_ops[1]) {
                    common_factor = left_mul_ops[0];
                    left_coeff = left_mul_ops[1];
                    right_coeff = right_mul_ops[0];
                } else if (left_mul_ops[1] == right_mul_ops[0]) {
                    common_factor = left_mul_ops[1];
                    left_coeff = left_mul_ops[0];
                    right_coeff = right_mul_ops[1];
                } else if (left_mul_ops[1] == right_mul_ops[1]) {
                    common_factor = left_mul_ops[1];
                    left_coeff = left_mul_ops[0];
                    right_coeff = right_mul_ops[0];
                }

                if (!common_factor) continue;

                // Check if we can only use this if the mul instructions have single use
                if (left_mul->get_users_ref().size() > 1 || right_mul->get_users_ref().size() > 1) {
                    continue;
                }

                // Create the new coefficient operation
                std::shared_ptr<ir::Instruction> coeff_op;
                if (add_inst) {
                    // b * a + c * a -> (b + c) * a
                    coeff_op = ir::Add::create(basic_block, left_coeff, right_coeff, gen_local_var_name());
                } else {
                    // b * a - c * a -> (b - c) * a
                    coeff_op = ir::Sub::create(basic_block, left_coeff, right_coeff, gen_local_var_name());
                }

                // Create the new multiplication
                auto new_mul = ir::Mul::create(basic_block, coeff_op, common_factor, gen_local_var_name());

                // Insert the new instructions before the current instruction
                basic_block->add_instruction((*it)->node, coeff_op);
                basic_block->add_instruction((*it)->node, new_mul);

                // Replace all uses
                util::replace_all_uses_with(*it, new_mul);

                // Mark instructions for removal
                to_remove.push_back(*it);
                to_remove.push_back(left_mul);
                to_remove.push_back(right_mul);

                modified = true;
            }

            // Remove dead instructions
            for (const auto &inst : to_remove) {
                util::remove_instruction(inst);
            }
        });
    });
}

// Optimize strength reduction: a * 2 -> a + a, etc.
void optimize_strength_reduction(ir::Module *module) {
    module->for_each_func([](auto &&function) {
        function->for_each_block([](auto &&basic_block) {
            auto &instructions = basic_block->get_instructions_ref();
            std::vector<std::shared_ptr<ir::Instruction>> to_remove;

            for (auto it = instructions.begin(); it != instructions.end(); ++it) {
                auto mul_inst = std::dynamic_pointer_cast<ir::Mul>(*it);
                if (!mul_inst) continue;

                auto left = mul_inst->get_operands_ref()[0];
                auto right = mul_inst->get_operands_ref()[1];

                // Check for a * 2 -> a + a
                auto const_right = std::dynamic_pointer_cast<ir::ConstantInt>(right);
                auto const_left = std::dynamic_pointer_cast<ir::ConstantInt>(left);

                std::shared_ptr<ir::Value> var = nullptr;
                int constant_val = 0;

                if (const_right && const_right->get_val() == 2) {
                    var = left;
                    constant_val = 2;
                } else if (const_left && const_left->get_val() == 2) {
                    var = right;
                    constant_val = 2;
                }

                if (var && constant_val == 2) {
                    // Create a + a instead of a * 2
                    auto add_inst = ir::Add::create(basic_block, var, var, gen_local_var_name());

                    // Insert before the mul instruction
                    basic_block->add_instruction(mul_inst->node, add_inst);

                    // Replace all uses
                    util::replace_all_uses_with(mul_inst, add_inst);

                    // Mark for removal
                    to_remove.push_back(mul_inst);
                    modified = true;
                }
            }

            // Remove dead instructions
            for (const auto &inst : to_remove) {
                util::remove_instruction(inst);
            }
        });
    });
}

// Optimize (C - x) + C = 2*C - x patterns
void optimize_constant_sub_add_patterns(ir::Module *module) {
    module->for_each_func([](auto &&function) {
        function->for_each_block([](auto &&basic_block) {
            auto &instructions = basic_block->get_instructions_ref();
            std::vector<std::shared_ptr<ir::Instruction>> to_remove;

            for (auto it = instructions.begin(); it != instructions.end(); ++it) {
                auto add_inst = std::dynamic_pointer_cast<ir::Add>(*it);
                if (!add_inst) continue;

                auto left = add_inst->get_operands_ref()[0];
                auto right = add_inst->get_operands_ref()[1];

                // Pattern 1: (C - x) + C = 2*C - x
                auto sub_l = std::dynamic_pointer_cast<ir::Sub>(left);
                auto c_r = std::dynamic_pointer_cast<ir::ConstantInt>(right);
                if (sub_l && c_r) {
                    auto sub_operands = sub_l->get_operands_ref();
                    auto c_l = std::dynamic_pointer_cast<ir::ConstantInt>(sub_operands[0]);
                    if (c_l && c_l->get_val() == c_r->get_val()) {
                        // Create 2*C - x
                        auto new_c = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), c_r->get_val() * 2);
                        auto new_sub = ir::Sub::create(basic_block, new_c, sub_operands[1], gen_local_var_name());

                        // Insert before the add instruction
                        basic_block->add_instruction(add_inst->node, new_sub);

                        // Replace all uses
                        util::replace_all_uses_with(add_inst, new_sub);

                        // Mark for removal
                        to_remove.push_back(add_inst);
                        if (sub_l->get_users_ref().size() == 1) {
                            to_remove.push_back(sub_l);
                        }
                        modified = true;
                        continue;
                    }
                }

                // Pattern 2: C + (C - x) = 2*C - x (symmetric case)
                auto sub_r = std::dynamic_pointer_cast<ir::Sub>(right);
                auto c_l = std::dynamic_pointer_cast<ir::ConstantInt>(left);
                if (sub_r && c_l) {
                    auto sub_operands = sub_r->get_operands_ref();
                    auto c_r_in_sub = std::dynamic_pointer_cast<ir::ConstantInt>(sub_operands[0]);
                    if (c_r_in_sub && c_r_in_sub->get_val() == c_l->get_val()) {
                        // Create 2*C - x
                        auto new_c = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), c_l->get_val() * 2);
                        auto new_sub = ir::Sub::create(basic_block, new_c, sub_operands[1], gen_local_var_name());

                        // Insert before the add instruction
                        basic_block->add_instruction(add_inst->node, new_sub);

                        // Replace all uses
                        util::replace_all_uses_with(add_inst, new_sub);

                        // Mark for removal
                        to_remove.push_back(add_inst);
                        if (sub_r->get_users_ref().size() == 1) {
                            to_remove.push_back(sub_r);
                        }
                        modified = true;
                    }
                }
            }

            // Remove dead instructions
            for (const auto &inst : to_remove) {
                util::remove_instruction(inst);
            }
        });
    });
}

// Optimize multiplication followed by division: (x * c1) / c2 → x * (c1/c2) when c1 % c2 == 0
void optimize_mul_div_patterns(ir::Module *module) {
    module->for_each_func([](auto &&function) {
        function->for_each_block([](auto &&basic_block) {
            auto &instructions = basic_block->get_instructions_ref();
            std::vector<std::shared_ptr<ir::Instruction>> to_remove;

            for (auto it = instructions.begin(); it != instructions.end(); ++it) {
                auto div_inst = std::dynamic_pointer_cast<ir::SDiv>(*it);
                if (!div_inst) continue;

                auto left = div_inst->get_operands_ref()[0];
                auto right = div_inst->get_operands_ref()[1];

                // Check pattern: sdiv (mul x, c1), c2
                auto mul_inst = std::dynamic_pointer_cast<ir::Mul>(left);
                auto c2 = std::dynamic_pointer_cast<ir::ConstantInt>(right);

                if (!mul_inst || !c2) continue;
                if (c2->get_val() == 0) continue;  // Avoid division by zero

                auto mul_operands = mul_inst->get_operands_ref();
                std::shared_ptr<ir::Value> x = nullptr;
                std::shared_ptr<ir::ConstantInt> c1 = nullptr;

                // Find the constant in multiplication
                if (auto const_left = std::dynamic_pointer_cast<ir::ConstantInt>(mul_operands[0])) {
                    c1 = const_left;
                    x = mul_operands[1];
                } else if (auto const_right = std::dynamic_pointer_cast<ir::ConstantInt>(mul_operands[1])) {
                    c1 = const_right;
                    x = mul_operands[0];
                }

                if (!c1 || !x) continue;

                // Check if c1 is divisible by c2
                if (c1->get_val() % c2->get_val() == 0) {
                    int new_const = c1->get_val() / c2->get_val();

                    if (new_const == 1) {
                        // (x * c1) / c1 = x
                        util::replace_all_uses_with(div_inst, x);
                        to_remove.push_back(div_inst);
                        if (mul_inst->get_users_ref().size() == 1) {
                            to_remove.push_back(mul_inst);
                        }
                    } else {
                        // (x * c1) / c2 = x * (c1/c2)
                        auto new_c = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), new_const);
                        auto new_mul = ir::Mul::create(basic_block, x, new_c, gen_local_var_name());

                        // Insert before the div instruction
                        basic_block->add_instruction(div_inst->node, new_mul);

                        // Replace all uses
                        util::replace_all_uses_with(div_inst, new_mul);

                        // Mark for removal
                        to_remove.push_back(div_inst);
                        if (mul_inst->get_users_ref().size() == 1) {
                            to_remove.push_back(mul_inst);
                        }
                    }
                    modified = true;
                }
            }

            // Remove dead instructions
            for (const auto &inst : to_remove) {
                util::remove_instruction(inst);
            }
        });
    });
}

// Optimize constant arithmetic chains by detecting and simplifying small constant expressions
void optimize_constant_chain_folding(ir::Module *module) {
    module->for_each_func([](auto &&function) {
        function->for_each_block([](auto &&basic_block) {
            auto &instructions = basic_block->get_instructions_ref();
            std::vector<std::shared_ptr<ir::Instruction>> to_remove;

            for (auto it = instructions.begin(); it != instructions.end(); ++it) {
                // Pattern: detect (x * small_const) / large_const where result is likely 0
                // Like: (x * 3) / 1000, when x < 333, result is always 0
                auto div_inst = std::dynamic_pointer_cast<ir::SDiv>(*it);
                if (!div_inst) continue;

                auto left = div_inst->get_operands_ref()[0];
                auto divisor = div_inst->get_operands_ref()[1];

                auto mul_inst = std::dynamic_pointer_cast<ir::Mul>(left);
                auto divisor_const = std::dynamic_pointer_cast<ir::ConstantInt>(divisor);

                if (!mul_inst || !divisor_const) continue;

                auto mul_ops = mul_inst->get_operands_ref();
                std::shared_ptr<ir::ConstantInt> multiplier = nullptr;
                std::shared_ptr<ir::Value> variable = nullptr;

                if (auto c = std::dynamic_pointer_cast<ir::ConstantInt>(mul_ops[0])) {
                    multiplier = c;
                    variable = mul_ops[1];
                } else if (auto c = std::dynamic_pointer_cast<ir::ConstantInt>(mul_ops[1])) {
                    multiplier = c;
                    variable = mul_ops[0];
                }

                if (!multiplier || !variable) continue;

                // Check for patterns like (x * 3) / 1000
                // If multiplier < divisor, this could often be 0 for reasonable range of x
                int mult_val = multiplier->get_val();
                int div_val = divisor_const->get_val();

                // Special case: if we can prove the division result is likely very small
                // For now, let's focus on more direct optimizations

                // Look ahead to see if there's a following multiplication
                auto next_it = std::next(it);
                if (next_it != instructions.end()) {
                    auto next_mul = std::dynamic_pointer_cast<ir::Mul>(*next_it);
                    if (next_mul) {
                        auto next_ops = next_mul->get_operands_ref();
                        if (next_ops[0] == div_inst) {
                            // Found pattern: div_result * constant
                            if (auto next_const = std::dynamic_pointer_cast<ir::ConstantInt>(next_ops[1])) {
                                // Optimize: (x * c1) / c2 * c3 → x * (c1 * c3) / c2
                                int combined_mult = mult_val * next_const->get_val();

                                // Check for exact division or near-identity patterns
                                if (combined_mult % div_val == 0) {
                                    // Perfect division: can simplify to x * (combined/divisor)
                                    int final_mult = combined_mult / div_val;
                                    if (final_mult == 0) {
                                        // Result is 0
                                        auto zero = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
                                        util::replace_all_uses_with(next_mul, zero);
                                        to_remove.push_back(next_mul);
                                        to_remove.push_back(div_inst);
                                        if (mul_inst->get_users_ref().size() == 1) {
                                            to_remove.push_back(mul_inst);
                                        }
                                        modified = true;
                                        ++it;  // Skip the next instruction since we processed it
                                        continue;
                                    } else if (final_mult == 1) {
                                        // Result is just the variable
                                        util::replace_all_uses_with(next_mul, variable);
                                        to_remove.push_back(next_mul);
                                        to_remove.push_back(div_inst);
                                        if (mul_inst->get_users_ref().size() == 1) {
                                            to_remove.push_back(mul_inst);
                                        }
                                        modified = true;
                                        ++it;  // Skip the next instruction
                                        continue;
                                    } else {
                                        // Result is x * final_mult
                                        auto new_const =
                                            std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), final_mult);
                                        auto new_mul =
                                            ir::Mul::create(basic_block, variable, new_const, gen_local_var_name());

                                        basic_block->add_instruction((*it)->node, new_mul);
                                        util::replace_all_uses_with(next_mul, new_mul);

                                        to_remove.push_back(next_mul);
                                        to_remove.push_back(div_inst);
                                        if (mul_inst->get_users_ref().size() == 1) {
                                            to_remove.push_back(mul_inst);
                                        }
                                        modified = true;
                                        ++it;  // Skip the next instruction
                                        continue;
                                    }
                                }
                            }
                        } else if (next_ops[1] == div_inst) {
                            // Found pattern: constant * div_result
                            if (auto next_const = std::dynamic_pointer_cast<ir::ConstantInt>(next_ops[0])) {
                                int combined_mult = mult_val * next_const->get_val();

                                if (combined_mult % div_val == 0) {
                                    int final_mult = combined_mult / div_val;
                                    if (final_mult == 0) {
                                        auto zero = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
                                        util::replace_all_uses_with(next_mul, zero);
                                        to_remove.push_back(next_mul);
                                        to_remove.push_back(div_inst);
                                        if (mul_inst->get_users_ref().size() == 1) {
                                            to_remove.push_back(mul_inst);
                                        }
                                        modified = true;
                                        ++it;
                                        continue;
                                    } else if (final_mult == 1) {
                                        util::replace_all_uses_with(next_mul, variable);
                                        to_remove.push_back(next_mul);
                                        to_remove.push_back(div_inst);
                                        if (mul_inst->get_users_ref().size() == 1) {
                                            to_remove.push_back(mul_inst);
                                        }
                                        modified = true;
                                        ++it;
                                        continue;
                                    } else {
                                        auto new_const =
                                            std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), final_mult);
                                        auto new_mul =
                                            ir::Mul::create(basic_block, variable, new_const, gen_local_var_name());

                                        basic_block->add_instruction((*it)->node, new_mul);
                                        util::replace_all_uses_with(next_mul, new_mul);

                                        to_remove.push_back(next_mul);
                                        to_remove.push_back(div_inst);
                                        if (mul_inst->get_users_ref().size() == 1) {
                                            to_remove.push_back(mul_inst);
                                        }
                                        modified = true;
                                        ++it;
                                        continue;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            // Remove dead instructions
            for (const auto &inst : to_remove) {
                util::remove_instruction(inst);
            }
        });
    });
}

}  // namespace opt::pass
