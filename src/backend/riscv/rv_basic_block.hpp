#ifndef GEECEECEE_RV_BASIC_BLOCK_HPP
#define GEECEECEE_RV_BASIC_BLOCK_HPP

#pragma once
#include <memory>
#include <string>
#include <vector>
#include "rv_instruction.hpp"
#include "rv_operand.hpp"

namespace backend::riscv {

class RVBasicBlock : public std::enable_shared_from_this<RVBasicBlock> {
public:
    using Ptr = std::shared_ptr<RVBasicBlock>;
    static Ptr create(std::string label = "");

    // 指令相关方法
    void add_inst(const RVInstPtr& inst);
    const auto& get_insts() const { return instructions; }

    // 前驱和后继块相关方法
    void add_pred(const Ptr& block);
    void add_succ(const Ptr& block);
    const auto& get_preds() const { return preds; }
    const auto& get_succs() const { return succs; }

    // 获取基本块名称/标签
    const std::string& get_name() const { return name; }
    void set_name(const std::string& label) { name = label; }

    // 创建标签操作数
    std::shared_ptr<RVLabel> get_label() const;

    // 输出方法
    std::string to_string() const; // label:\n  inst\n  inst\n
    std::string dump() const;      // 与Java版本匹配的dump方法

private:
    explicit RVBasicBlock(std::string l) : name(std::move(l)) {}
    
    std::string                name;
    std::vector<RVInstPtr>     instructions;
    std::vector<Ptr>          preds;    // 前驱块列表
    std::vector<Ptr>          succs;    // 后继块列表
};

} // namespace backend::riscv

#endif
