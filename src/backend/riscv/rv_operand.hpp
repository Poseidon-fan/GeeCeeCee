#ifndef GEECEECEE_RV_OPERAND_HPP
#define GEECEECEE_RV_OPERAND_HPP

#pragma once
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace backend::riscv {

class RVInstruction; // 前向声明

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

    void add_use(const std::shared_ptr<RVInstruction>& inst);
    void remove_use(const std::shared_ptr<RVInstruction>& inst);
    const auto& get_uses() const { return uses; }

private:
    RVRegister(int id, std::string alias);
    int         phys_id;
    std::string nick;
    std::vector<std::weak_ptr<RVInstruction>> uses; // 避免循环引用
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

/* -------- Symbol Address Parts -------- */
class RVHi final : public RVOperand,
                   public std::enable_shared_from_this<RVHi> {
public:
    using Ptr = std::shared_ptr<RVHi>;
    static Ptr create(std::string name);
    Kind        get_kind() const override { return Kind::LABEL; }
    std::string to_string() const override;

private:
    explicit RVHi(std::string n) : name(std::move(n)) {}
    std::string name;
};

class RVLo final : public RVOperand,
                   public std::enable_shared_from_this<RVLo> {
public:
    using Ptr = std::shared_ptr<RVLo>;
    static Ptr create(std::string name);
    Kind        get_kind() const override { return Kind::LABEL; }
    std::string to_string() const override;

private:
    explicit RVLo(std::string n) : name(std::move(n)) {}
    std::string name;
};

/* -------- Stack Location -------- */
class RVStk final : public RVOperand,
                    public std::enable_shared_from_this<RVStk> {
public:
    using Ptr = std::shared_ptr<RVStk>;
    static Ptr create(int offset);
    Kind        get_kind() const override { return Kind::IMM; } // Treat as immediate-like for categorization
    std::string to_string() const override;
    int get_offset() const { return offset; }

private:
    explicit RVStk(int o) : offset(o) {}
    int offset; // offset from sp
};

} // namespace backend::riscv


#endif
