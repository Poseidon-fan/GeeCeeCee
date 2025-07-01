#ifndef GEECEECEE_RV_OPERAND_HPP
#define GEECEECEE_RV_OPERAND_HPP

#pragma once
#include <memory>
#include <string>
#include <variant>

namespace backend::riscv {

struct RVOperand {
    enum class Kind { REG, IMM, LABEL };
    virtual ~RVOperand() = default;
    virtual Kind      get_kind()  const = 0;
    virtual std::string to_string() const = 0;
};

/* -------- Register -------- */
class RVRegister final : public RVOperand,
                         public std::enable_shared_from_this<RVRegister> {
public:
    using Ptr = std::shared_ptr<RVRegister>;
    static Ptr create(int phys_id, std::string alias = "");
    Kind        get_kind() const override { return Kind::REG; }
    int         id()       const { return phys_id; }
    std::string to_string() const override;

private:
    RVRegister(int id, std::string alias);
    int         phys_id;
    std::string nick;
};

/* -------- Immediate -------- */
class RVImmediate final : public RVOperand,
                          public std::enable_shared_from_this<RVImmediate> {
public:
    using Ptr = std::shared_ptr<RVImmediate>;
    static Ptr create(long long val);
    Kind        get_kind() const override { return Kind::IMM; }
    long long   value()     const { return val; }
    std::string to_string() const override;

private:
    explicit RVImmediate(long long v) : val(v) {}
    long long val;
};

/* -------- Label / Symbol -------- */
class RVLabel final : public RVOperand,
                      public std::enable_shared_from_this<RVLabel> {
public:
    using Ptr = std::shared_ptr<RVLabel>;
    static Ptr create(std::string name);
    Kind        get_kind() const override { return Kind::LABEL; }
    std::string to_string() const override { return name; }

private:
    explicit RVLabel(std::string n) : name(std::move(n)) {}
    std::string name;
};

} // namespace backend::riscv


#endif
