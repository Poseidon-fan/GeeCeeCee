#include "rv_operand.hpp"

#include <array>
#include <cstring>
#include <utility>

#include "ir/value.hpp"
#include "rv_function.hpp"
#include "rv_global_var.hpp"
#include "rv_instruction.hpp"

namespace backend::riscv {

// A basic mapping for ABI names. A more robust solution might be needed later.
const char *const REGISTER_NAMES[] = {"zero", "ra", "sp", "gp", "tp",  "t0",  "t1", "t2", "s0", "s1", "a0",
                                      "a1",   "a2", "a3", "a4", "a5",  "a6",  "a7", "s2", "s3", "s4", "s5",
                                      "s6",   "s7", "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"};

/* -------- Base RVOperand Def-Use Management -------- */
void RVOperand::add_use(const std::shared_ptr<RVInstruction> &inst) { uses.emplace_back(inst); }

void RVOperand::remove_use(const std::shared_ptr<RVInstruction> &inst) {
    uses.erase(std::remove_if(uses.begin(),
                              uses.end(),
                              [&inst](const std::weak_ptr<RVInstruction> &weak_inst) {
                                  auto locked = weak_inst.lock();
                                  return !locked || locked == inst;
                              }),
               uses.end());
}

const std::vector<std::weak_ptr<RVInstruction>> &RVOperand::get_uses() const { return uses; }

void RVOperand::replace_all_uses(const std::shared_ptr<RVOperand> &new_operand) {
    // Create a copy of the uses vector to avoid iterator invalidation
    auto uses_copy = uses;

    for (auto &weak_inst : uses_copy) {
        if (auto inst = weak_inst.lock()) {
            // For now, we only support replacing registers in instructions
            // This is a limitation of the current instruction interface
            if (auto old_reg = std::dynamic_pointer_cast<RVRegister>(shared_from_this())) {
                if (auto new_reg = std::dynamic_pointer_cast<RVRegister>(new_operand)) {
                    inst->replace_use(old_reg, new_reg);
                }
            }
            // 新增：通用 operand 替换
            // 避免使用 shared_from_this() 来防止循环引用
            // inst->replace_operands(std::static_pointer_cast<RVOperand>(shared_from_this()), new_operand);
        }
    }

    // Clear the uses since they all should have been transferred
    uses.clear();
}

/* -------- Register -------- */
RVRegister::Ptr RVRegister::create(int phys_id, const std::string &name) {
    return std::shared_ptr<RVRegister>(new RVRegister(phys_id, name));
}

RVRegister::Ptr RVRegister::create(int phys_id, const std::string &name, RVRegister::Type type) {
    return std::shared_ptr<RVRegister>(new RVRegister(phys_id, name, type));
}

std::string RVRegister::to_string() const {
    if (!_name.empty()) {
        return _name;  // Use alias like "fa0" if it exists
    }
    if (_phys_id >= 0 && _phys_id < 32) {
        return REGISTER_NAMES[_phys_id];
    }
    return "x" + std::to_string(_phys_id);
}

void RVRegister::add_use(const std::shared_ptr<RVInstruction> &inst) { RVOperand::add_use(inst); }

void RVRegister::remove_use(const std::shared_ptr<RVInstruction> &inst) { RVOperand::remove_use(inst); }

/* -------- Immediate -------- */
RVImmediate::Ptr RVImmediate::create(long long val) { return std::shared_ptr<RVImmediate>(new RVImmediate(val)); }

RVImmediate::Ptr RVImmediate::create() { return std::shared_ptr<RVImmediate>(new RVImmediate(1)); }

RVImmediate::RVImmediate(long long val) : val(val) {}

std::string RVImmediate::to_string() const { return std::to_string(val); }

/* -------- Label / Symbol -------- */
RVLabel::Ptr RVLabel::create(std::string name) { return std::shared_ptr<RVLabel>(new RVLabel(std::move(name))); }

/* -------- Stack Location -------- */
RVStk::Ptr RVStk::create(int offset) { return std::shared_ptr<RVStk>(new RVStk(offset)); }

std::string RVStk::to_string() const { return std::to_string(_offset) + "(sp)"; }

/* -------- Stack Fixer -------- */
RVStackFixer::Ptr RVStackFixer::create(std::shared_ptr<RVFunction> function, int extra_offset) {
    return std::shared_ptr<RVStackFixer>(new RVStackFixer(std::move(function), extra_offset));
}

RVStackFixer::RVStackFixer(std::shared_ptr<RVFunction> function, int extra_offset)
    : _function(function), _extra_offset(extra_offset) {}

std::string RVStackFixer::to_string() const {
    auto function = _function.lock();
    if (!function) {
        // Fallback if function is no longer available
        return std::to_string(_extra_offset) + "(sp)";
    }

    int stack_position = function->get_stack_size();

    // Mimic the Java logic:
    // if (function.getStackPosition() == 0) return Integer.toString(offset);
    // else return Integer.toString(function.getStackPosition() - 1 -
    //             (function.getStackPosition() - 1) % 16 + 16 + offset);
    if (stack_position == 0) {
        return std::to_string(_extra_offset) + "(sp)";
    } else {
        int aligned_offset = stack_position - 1 - (stack_position - 1) % 16 + 16 + _extra_offset;
        return std::to_string(aligned_offset) + "(sp)";
    }
}

/* -------- Symbol Address Parts -------- */
RVHi::Ptr RVHi::create(RVLabel::Ptr label) { return std::shared_ptr<RVHi>(new RVHi(std::move(label))); }

RVHi::RVHi(RVLabel::Ptr label) : _label(std::move(label)) {}

std::string RVHi::to_string() const { return "%hi(" + _label->name() + ")"; }

RVLabel::Ptr RVHi::get_label() const { return _label; }

RVLo::Ptr RVLo::create(RVLabel::Ptr label) { return std::shared_ptr<RVLo>(new RVLo(std::move(label))); }

RVLo::RVLo(RVLabel::Ptr label) : _label(std::move(label)) {}

std::string RVLo::to_string() const { return "%lo(" + _label->name() + ")"; }

RVLabel::Ptr RVLo::get_label() const { return _label; }

/* -------- Virtual Register -------- */
RVVirtualRegister::Ptr RVVirtualRegister::create(int index,
                                                 RVVirtualRegister::RegType reg_type,
                                                 std::shared_ptr<RVFunction> function) {
    auto vir_reg = std::shared_ptr<RVVirtualRegister>(new RVVirtualRegister(index, reg_type, function));

    // Register the virtual register with the function after construction
    if (function) {
        function->add_virtual_register(vir_reg);
    }

    return vir_reg;
}

RVVirtualRegister::RVVirtualRegister(int index, RegType reg_type, std::shared_ptr<RVFunction> function)
    : _index(index), _reg_type(reg_type), _function(function) {
    // Generate name based on type and index, mimicking Java logic
    if (reg_type == RegType::INT_TYPE) {
        _name = "%int" + std::to_string(index);
    } else {
        _name = "%float" + std::to_string(index);
    }

    // Register this virtual register with the function
    if (function) {
        // Note: We can't call function->add_virtual_register(shared_from_this()) here
        // because the object is not fully constructed yet. This needs to be done
        // from the create() method after construction.
    }
}

}  // namespace backend::riscv
