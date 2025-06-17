#ifndef GEECEECEE_IR_INSTRUCTION_HPP
#define GEECEECEE_IR_INSTRUCTION_HPP
#include <memory>
#include <string>
#include <vector>

#include "type.hpp"
#include "value.hpp"
namespace ir {
class Ret : public Instruction {
public:
    // return a value
    [[nodiscard]] inline static std::shared_ptr<Ret> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                            const std::shared_ptr<Value> &val,
                                                            std::string name = "");
    // return void
    [[nodiscard]] inline static std::shared_ptr<Ret> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                            std::string name = "");

    std::string to_string() const override;

private:
    explicit Ret(const std::shared_ptr<BasicBlock> &parent_block,
                 const std::shared_ptr<Type> &val_type,
                 std::string name = "")
        : Instruction(val_type, InstructionType::RET, parent_block, name), is_void(false) {}
    explicit Ret(const std::shared_ptr<BasicBlock> &parent_block, std::string name = "")
        : Instruction(VoidType::get(), InstructionType::RET, parent_block, name), is_void(true) {}

private:
    bool is_void;
};

class Br : public Instruction {
public:
    // unconditional jump
    [[nodiscard]] inline static std::shared_ptr<Br> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                           const std::shared_ptr<BasicBlock> &target,
                                                           std::string name);
    // conditional jump
    [[nodiscard]] inline static std::shared_ptr<Br> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                           const std::shared_ptr<Value> &cond,
                                                           const std::shared_ptr<BasicBlock> &true_target,
                                                           const std::shared_ptr<BasicBlock> &false_target,
                                                           std::string name = "");

    [[nodiscard]] constexpr bool is_cond_branch() const;
    std::string to_string() const override;

private:
    explicit Br(const std::shared_ptr<BasicBlock> &parent_block, std::string name)
        : Instruction(LabelType::get(), InstructionType::BR, parent_block, name) {}
};

// public abstract class for binary instruction
template <Instruction::InstructionType ty>
class BinaryInstructionImpl : public Instruction {
    static_assert(ty >= InstructionType::ADD && ty <= InstructionType::XOR);

public:
    [[nodiscard]] inline static std::shared_ptr<BinaryInstructionImpl<ty>> create(
        const std::shared_ptr<BasicBlock> &parent_block,
        const std::shared_ptr<Value> &left,
        const std::shared_ptr<Value> &right,
        std::string name = "");

    std::string to_string() const override;

private:
    explicit BinaryInstructionImpl(const std::shared_ptr<BasicBlock> &parent_block,
                                   const std::shared_ptr<Type> &type,
                                   std::string name = "")
        : Instruction(type, ty, parent_block, name) {}
};

using Add = BinaryInstructionImpl<Instruction::InstructionType::ADD>;
using Sub = BinaryInstructionImpl<Instruction::InstructionType::SUB>;
using Mul = BinaryInstructionImpl<Instruction::InstructionType::MUL>;
using UDiv = BinaryInstructionImpl<Instruction::InstructionType::UDIV>;
using SDiv = BinaryInstructionImpl<Instruction::InstructionType::SDIV>;
using URem = BinaryInstructionImpl<Instruction::InstructionType::UREM>;
using SRem = BinaryInstructionImpl<Instruction::InstructionType::SREM>;
using FAdd = BinaryInstructionImpl<Instruction::InstructionType::FADD>;
using FSub = BinaryInstructionImpl<Instruction::InstructionType::FSUB>;
using FMul = BinaryInstructionImpl<Instruction::InstructionType::FMUL>;
using FDiv = BinaryInstructionImpl<Instruction::InstructionType::FDIV>;
using FRem = BinaryInstructionImpl<Instruction::InstructionType::FREM>;
using Shl = BinaryInstructionImpl<Instruction::InstructionType::SHL>;
using LShr = BinaryInstructionImpl<Instruction::InstructionType::LSHR>;
using AShr = BinaryInstructionImpl<Instruction::InstructionType::ASHR>;
using And = BinaryInstructionImpl<Instruction::InstructionType::AND>;
using Or = BinaryInstructionImpl<Instruction::InstructionType::OR>;
using Xor = BinaryInstructionImpl<Instruction::InstructionType::XOR>;

template <Instruction::InstructionType ty>
class ConversionInstrcutionImpl : public Instruction {
    static_assert(ty >= InstructionType::TRUNC && ty <= InstructionType::SITOFP);

public:
    [[nodiscard]] inline static std::shared_ptr<ConversionInstrcutionImpl<ty>> create(
        const std::shared_ptr<BasicBlock> &parent_block,
        const std::shared_ptr<Value> &val,
        const std::shared_ptr<Type> &target_type,
        std::string name);

    std::string to_string() const override;

private:
    explicit ConversionInstrcutionImpl(const std::shared_ptr<BasicBlock> &parent_block,
                                       const std::shared_ptr<Type> &type,
                                       std::string name = "")
        : Instruction(type, ty, parent_block, name) {}
};

using Trunc = ConversionInstrcutionImpl<Instruction::InstructionType::TRUNC>;
using ZExt = ConversionInstrcutionImpl<Instruction::InstructionType::ZEXT>;
using SExt = ConversionInstrcutionImpl<Instruction::InstructionType::SEXT>;
using FPToUI = ConversionInstrcutionImpl<Instruction::InstructionType::FPTOUI>;
using FPToSI = ConversionInstrcutionImpl<Instruction::InstructionType::FPTOSI>;
using UIToFP = ConversionInstrcutionImpl<Instruction::InstructionType::UITOFP>;
using SIToFP = ConversionInstrcutionImpl<Instruction::InstructionType::SITOFP>;

class FNeg : public Instruction {
public:
    [[nodiscard]] inline static std::shared_ptr<FNeg> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                             const std::shared_ptr<Value> &val,
                                                             std::string name = "");

    std::string to_string() const override;

private:
    explicit FNeg(const std::shared_ptr<BasicBlock> &parent_block, std::string name = "")
        : Instruction(FloatType::get(), InstructionType::FNEG, parent_block, name) {}
};

class Alloca : public Instruction {
public:
    [[nodiscard]] inline static std::shared_ptr<Alloca> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                               const std::shared_ptr<Type> &content_type,
                                                               std::string name = "");

    std::string to_string() const override;

private:
    explicit Alloca(const std::shared_ptr<BasicBlock> &parent_block,
                    const std::shared_ptr<Type> &content_type,
                    std::string name = "")
        : Instruction(PointerType::get(content_type), InstructionType::ALLOCA, parent_block, name) {}
};

class Load : public Instruction {
public:
    [[nodiscard]] inline static std::shared_ptr<Load> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                             const std::shared_ptr<Value> &addr,
                                                             std::string name = "");

    std::string to_string() const override;

private:
    explicit Load(const std::shared_ptr<BasicBlock> &parent_block,
                  const std::shared_ptr<Type> &type,
                  std::string name = "")
        : Instruction(type, InstructionType::LOAD, parent_block, name) {}
};

class Store : public Instruction {
public:
    [[nodiscard]] inline static std::shared_ptr<Store> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                              const std::shared_ptr<Value> &val,
                                                              const std::shared_ptr<Value> &addr,
                                                              std::string name = "");

    std::string to_string() const override;

private:
    explicit Store(const std::shared_ptr<BasicBlock> &parent_block, std::string name = "")
        : Instruction(VoidType::get(), InstructionType::STORE, parent_block, name) {}
};

class ICmp : public Instruction {
public:
    enum class ICmpType { EQ, NE, UGT, UGE, ULT, ULE, SGT, SGE, SLT, SLE };
    friend ICmpType operator~(ICmpType cmp_type);

public:
    [[nodiscard]] inline static std::shared_ptr<ICmp> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                             ICmpType cmp_type,
                                                             const std::shared_ptr<Value> &left,
                                                             const std::shared_ptr<Value> &right,
                                                             std::string name = "");

    std::string to_string() const override;

private:
    explicit ICmp(const std::shared_ptr<BasicBlock> &parent_block, ICmpType cmp_type, std::string name)
        : Instruction(IntegerType::get(1), InstructionType::ICMP, parent_block, name), cmp_type(cmp_type) {}

private:
    ICmpType cmp_type;
};

class FCmp : public Instruction {
public:
    // clang-format off
    enum class FCmpType {
        OEQ, OGT, OGE, OLT, OLE, ONE, ORD,
        UEQ, UGT, UGE, ULT, ULE, UNE, UNO,
    };
    // clang-format on
    friend FCmpType operator~(FCmpType cmp_type);

public:
    [[nodiscard]] inline static std::shared_ptr<FCmp> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                             FCmpType cmp_type,
                                                             const std::shared_ptr<Value> &left,
                                                             const std::shared_ptr<Value> &right,
                                                             std::string name = "");

    std::string to_string() const override;

private:
    explicit FCmp(const std::shared_ptr<BasicBlock> &parent_block, FCmpType cmp_type, std::string name)
        : Instruction(IntegerType::get(1), InstructionType::FCMP, parent_block, name), cmp_type(cmp_type) {}

private:
    FCmpType cmp_type;
};

class Call : public Instruction {
public:
    [[nodiscard]] inline static std::shared_ptr<Call> create(const std::shared_ptr<BasicBlock> &parent_block,
                                                             const std::shared_ptr<Function> &function,
                                                             const std::vector<std::shared_ptr<Value>> &args,
                                                             std::string name = "");

    std::string to_string() const override;

private:
    explicit Call(const std::shared_ptr<BasicBlock> &parent_block,
                  const std::shared_ptr<Type> &type,
                  std::string name = "")
        : Instruction(type, InstructionType::CALL, parent_block, name) {}
};

class Getelementptr : public Instruction {
public:
    [[nodiscard]] inline static std::shared_ptr<Getelementptr> create(
        const std::shared_ptr<BasicBlock> &parent_block,
        const std::shared_ptr<Value> &ptr,
        const std::vector<std::shared_ptr<Value>> &indexes,
        std::string name = "");

    std::string to_string() const override;

private:
    explicit Getelementptr(const std::shared_ptr<BasicBlock> &parent_block,
                           const std::shared_ptr<Type> &type,
                           std::string name = "")
        : Instruction(type, InstructionType::GETELEMENTPTR, parent_block, name) {}
};

}  // namespace ir
#endif
