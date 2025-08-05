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

namespace opt::pass {
static bool modified = false;
void fold_cal_inst(ir::Module *module);
std::shared_ptr<ir::Value> simplify_inst(std::shared_ptr<ir::Instruction> inst);

bool ConstFold::run(ir::Module *module) {
    logger::INFO("Running ConstFold...");
    modified = false;
    fold_cal_inst(module);

    return modified;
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
        }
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
        }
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
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(left); const_int && const_int->get_val() == 0) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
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
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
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
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(left); const_int && const_int->get_val() == 0) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            return std::nullopt;
        },
        // a % 1 = 0
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(right); const_int && const_int->get_val() == 1) return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            return std::nullopt;
        }
    }},
    // FRem
    {ir::Instruction::InstructionType::FREM, {
        // a % 1.0 = 0.0
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(right); const_float && const_float->get_val() == 1.0) return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), 0.0F);
            return std::nullopt;
        },
        // 0.0 % a = 0.0
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(left); const_float && const_float->get_val() == 0.0) return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), 0.0F);
            return std::nullopt;
        },
        // a % 1.0 = 0.0
        [](auto left, auto right) -> std::optional<std::shared_ptr<ir::Value>> {
            if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(right); const_float && const_float->get_val() == 1.0) return std::make_shared<ir::ConstantFloat>(ir::FloatType::get(), 0.0F);
            return std::nullopt;
        }
    }}

};
// clang-format on

template <ir::Instruction::InstructionType ty>
std::shared_ptr<ir::Value> simplify_binary_inst(std::shared_ptr<ir::Instruction> inst) {
    static_assert(ty >= ir::Instruction::InstructionType::ADD && ty <= ir::Instruction::InstructionType::FREM);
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

    // a == a
    if ((ty == ir::Instruction::InstructionType::ICMP &&
         std::dynamic_pointer_cast<ir::ICmp>(inst)->get_cmp_type() == ir::ICmp::ICmpType::EQ) ||
        (ty == ir::Instruction::InstructionType::FCMP &&
         std::dynamic_pointer_cast<ir::FCmp>(inst)->get_cmp_type() == ir::FCmp::FCmpType::OEQ) ||
        (ty == ir::Instruction::InstructionType::FCMP &&
         std::dynamic_pointer_cast<ir::FCmp>(inst)->get_cmp_type() == ir::FCmp::FCmpType::UEQ)) {
        if (left == right) {
            return std::make_shared<ir::ConstantInt>(ir::IntegerType::get(1), 1);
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

}  // namespace opt::pass
