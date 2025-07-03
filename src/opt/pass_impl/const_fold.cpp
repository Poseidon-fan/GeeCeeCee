#include <memory>
#include <optional>

#include "ir/instruction.hpp"
#include "ir/module.hpp"
#include "ir/value.hpp"
#include "log.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
void fold_cal_inst(ir::Module *module);
std::shared_ptr<ir::Value> simplify_inst(std::shared_ptr<ir::Instruction> inst);

void ConstFold::run(ir::Module *module) {
    logger::INFO("ConstFold::run");
    fold_cal_inst(module);
}

void fold_cal_inst(ir::Module *module) {
    module->for_each_func([](auto &&function) {
        function->for_each_block([](auto &&basic_block) {
            auto &instructions = basic_block->get_instructions_ref();
            for (auto it = instructions.begin(); it != instructions.end();) {
                auto inst = *it;
                auto new_val = simplify_inst(inst);
                if (new_val != inst) {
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
        case ir::Instruction::InstructionType::UDIV:
        case ir::Instruction::InstructionType::SDIV:
        case ir::Instruction::InstructionType::FDIV: return *left_const / *right_const;
        case ir::Instruction::InstructionType::UREM:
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

        default: __builtin_unreachable();
    }
    // clang-format on
}

template <ir::Instruction::InstructionType ty>
std::shared_ptr<ir::Value> simplify_binary_inst(std::shared_ptr<ir::Instruction> inst) {
    static_assert(ty >= ir::Instruction::InstructionType::ADD && ty <= ir::Instruction::InstructionType::FREM);
    auto left = inst->get_operands_ref()[0];
    auto right = inst->get_operands_ref()[1];

    // try fold constant
    if (auto const_val = try_fold_binary_constant(inst, left, right)) {
        return const_val.value();
    }

    // TODO more
    return inst;
}

std::shared_ptr<ir::Value> simplify_inst(std::shared_ptr<ir::Instruction> inst) {
    // clang-format off
    switch (inst->get_ins_type()) {
        case ir::Instruction::InstructionType::ADD: return simplify_binary_inst<ir::Instruction::InstructionType::ADD>(inst);
        case ir::Instruction::InstructionType::SUB: return simplify_binary_inst<ir::Instruction::InstructionType::SUB>(inst);
        case ir::Instruction::InstructionType::MUL: return simplify_binary_inst<ir::Instruction::InstructionType::MUL>(inst);
        case ir::Instruction::InstructionType::UDIV: return simplify_binary_inst<ir::Instruction::InstructionType::UDIV>(inst);
        case ir::Instruction::InstructionType::SDIV: return simplify_binary_inst<ir::Instruction::InstructionType::SDIV>(inst);
        case ir::Instruction::InstructionType::UREM: return simplify_binary_inst<ir::Instruction::InstructionType::UREM>(inst);
        case ir::Instruction::InstructionType::SREM: return simplify_binary_inst<ir::Instruction::InstructionType::SREM>(inst);
        case ir::Instruction::InstructionType::FADD: return simplify_binary_inst<ir::Instruction::InstructionType::FADD>(inst);
        case ir::Instruction::InstructionType::FSUB: return simplify_binary_inst<ir::Instruction::InstructionType::FSUB>(inst);
        case ir::Instruction::InstructionType::FMUL: return simplify_binary_inst<ir::Instruction::InstructionType::FMUL>(inst);
        case ir::Instruction::InstructionType::FDIV: return simplify_binary_inst<ir::Instruction::InstructionType::FDIV>(inst);
        case ir::Instruction::InstructionType::FREM: return simplify_binary_inst<ir::Instruction::InstructionType::FREM>(inst);
        // TODO more
        default: return inst;
    }
    // clang-format on
}

}  // namespace opt::pass
