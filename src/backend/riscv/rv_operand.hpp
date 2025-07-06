#ifndef GEECEECEE_RV_OPERAND_HPP
#define GEECEECEE_RV_OPERAND_HPP

#pragma once
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace backend::riscv {

class RVInstruction;  // 前向声明
class RVFunction;     // Forward declaration

class RVOperand : public std::enable_shared_from_this<RVOperand> {
public:
    enum class Kind { REG, IMM, LABEL, STK, HI, LO, STACK_FIXER, VIRTUAL_REG };
    virtual Kind get_kind() const = 0;
    virtual std::string to_string() const = 0;
    virtual ~RVOperand() = default;

    // 判断是否为预着色寄存器（默认非寄存器返回false）
    virtual bool is_precolored() const { return false; }

    // Def-Use chain management
    virtual void add_use(const std::shared_ptr<RVInstruction> &inst);
    virtual void remove_use(const std::shared_ptr<RVInstruction> &inst);
    virtual const std::vector<std::weak_ptr<RVInstruction>> &get_uses() const;
    virtual void replace_all_uses(const std::shared_ptr<RVOperand> &new_operand);

protected:
    std::vector<std::weak_ptr<RVInstruction>> uses;  // Track which instructions use this operand
};

using RVOperandPtr = std::shared_ptr<RVOperand>;

/* -------- Register -------- */
class RVRegister : public RVOperand {
public:
    enum class Type { INT, FLOAT };

    using Ptr = std::shared_ptr<RVRegister>;
    static Ptr create(int phys_id, const std::string &name = "");
    static Ptr create(int phys_id, const std::string &name, Type type);
    Kind get_kind() const override { return Kind::REG; }
    int get_phys_id() const { return _phys_id; }
    std::string to_string() const override;

    // 判断是否为预着色寄存器（物理寄存器）
    virtual bool is_precolored() const override { return true; }

    // 获取寄存器类型（整数或浮点）
    virtual Type get_type() const { return _type; }

    // Enhanced Def-Use chain management for registers
    void add_use(const std::shared_ptr<RVInstruction> &inst) override;
    void remove_use(const std::shared_ptr<RVInstruction> &inst) override;

private:
    RVRegister(int phys_id, std::string name, Type type = Type::INT)
        : _phys_id(phys_id), _name(std::move(name)), _type(type) {}
    int _phys_id;
    std::string _name;  // e.g. fa0, ra
    Type _type;         // 寄存器类型
};

/* -------- Virtual Register -------- */
class RVVirtualRegister : public RVOperand {
public:
    enum class RegType { INT_TYPE, FLOAT_TYPE };

    using Ptr = std::shared_ptr<RVVirtualRegister>;
    static Ptr create(int index, RegType reg_type, std::shared_ptr<RVFunction> function);
    Kind get_kind() const override { return Kind::VIRTUAL_REG; }
    std::string to_string() const override { return _name; }

    int get_index() const { return _index; }
    RegType get_reg_type() const { return _reg_type; }
    std::shared_ptr<RVFunction> get_function() const { return _function.lock(); }

    // 虚拟寄存器不是预着色的
    bool is_precolored() const override { return false; }

    // 获取寄存器类型（整数或浮点）
    RVRegister::Type get_type() const {
        return (_reg_type == RegType::INT_TYPE) ? RVRegister::Type::INT : RVRegister::Type::FLOAT;
    }

private:
    RVVirtualRegister(int index, RegType reg_type, std::shared_ptr<RVFunction> function);
    int _index;
    RegType _reg_type;
    std::string _name;
    std::weak_ptr<RVFunction> _function;  // Use weak_ptr to avoid circular reference
};

/* -------- Immediate -------- */
class RVImmediate : public RVOperand {
public:
    using Ptr = std::shared_ptr<RVImmediate>;
    static Ptr create(long long val);
    static Ptr create();
    Kind get_kind() const override { return Kind::IMM; }
    long long value() const { return val; }
    std::string to_string() const override;

private:
    RVImmediate(long long val);
    long long val;
};

/* -------- Label / Symbol -------- */
class RVLabel : public RVOperand {
public:
    using Ptr = std::shared_ptr<RVLabel>;
    static Ptr create(std::string name);
    Kind get_kind() const override { return Kind::LABEL; }
    std::string to_string() const override { return _name; }
    const std::string &name() const { return _name; }

private:
    RVLabel(std::string name) : _name(std::move(name)) {}
    std::string _name;
};

/* -------- Stack Location -------- */
class RVStk : public RVOperand {
public:
    using Ptr = std::shared_ptr<RVStk>;
    static Ptr create(int offset);
    Kind get_kind() const override { return Kind::STK; }
    std::string to_string() const override;
    int get_offset() const { return _offset; }

private:
    RVStk(int offset) : _offset(offset) {}
    int _offset;
};

/* -------- Stack Fixer -------- */
class RVStackFixer : public RVOperand {
public:
    using Ptr = std::shared_ptr<RVStackFixer>;
    static Ptr create(std::shared_ptr<RVFunction> function, int extra_offset);
    Kind get_kind() const override { return Kind::STACK_FIXER; }
    std::string to_string() const override;
    int get_extra_offset() const { return _extra_offset; }
    std::shared_ptr<RVFunction> get_function() const { return _function.lock(); }

private:
    RVStackFixer(std::shared_ptr<RVFunction> function, int extra_offset);
    std::weak_ptr<RVFunction> _function;  // Use weak_ptr to avoid circular reference
    int _extra_offset;
};

/* -------- Symbol Address Parts -------- */
class RVHi : public RVOperand {
public:
    using Ptr = std::shared_ptr<RVHi>;
    static Ptr create(RVLabel::Ptr label);
    Kind get_kind() const override { return Kind::HI; }
    std::string to_string() const override;
    RVLabel::Ptr get_label() const;

private:
    RVHi(RVLabel::Ptr label);
    RVLabel::Ptr _label;
};

class RVLo : public RVOperand {
public:
    using Ptr = std::shared_ptr<RVLo>;
    static Ptr create(RVLabel::Ptr label);
    Kind get_kind() const override { return Kind::LO; }
    std::string to_string() const override;
    RVLabel::Ptr get_label() const;

private:
    RVLo(RVLabel::Ptr label);
    RVLabel::Ptr _label;
};

}  // namespace backend::riscv

#endif
