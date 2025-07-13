#ifndef GEECEECEE_RV_BASIC_BLOCK_HPP
#define GEECEECEE_RV_BASIC_BLOCK_HPP

#pragma once
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "rv_instruction.hpp"
#include "rv_operand.hpp"

namespace backend::riscv {

class RVFunction;  // Forward declaration

// 活跃信息结构体
struct BlockLiveInfo {
    std::unordered_set<std::shared_ptr<RVRegister>> live_use;
    std::unordered_set<std::shared_ptr<RVRegister>> live_def;
    std::unordered_set<std::shared_ptr<RVRegister>> live_in;
    std::unordered_set<std::shared_ptr<RVRegister>> live_out;
};

class RVBasicBlock : public std::enable_shared_from_this<RVBasicBlock> {
public:
    using Ptr = std::shared_ptr<RVBasicBlock>;
    static Ptr create(std::string label = "");

    // 指令相关方法
    void add_inst(const RVInstPtr &inst);
    const auto &get_insts() const { return instructions; }

    // 前驱和后继块相关方法
    void add_pred(const Ptr &block);
    void add_succ(const Ptr &block);
    const auto &get_preds() const { return preds; }
    const auto &get_succs() const { return succs; }

    // 获取基本块名称/标签
    const std::string &get_name() const { return name; }
    void set_name(const std::string &label) { name = label; }

    // 创建标签操作数
    std::shared_ptr<RVLabel> get_label() const;

    // 输出方法
    std::string to_string() const;  // label:\n  inst\n  inst\n
    std::string dump() const;       // 与Java版本匹配的dump方法

    // 活跃信息相关接口
    BlockLiveInfo &get_live_info() { return live_info; }
    const BlockLiveInfo &get_live_info() const { return live_info; }
    void set_live_info(const BlockLiveInfo &info) { live_info = info; }

    // 函数对象管理
    void set_function(std::shared_ptr<RVFunction> func);
    std::shared_ptr<RVFunction> get_function() const;

private:
    explicit RVBasicBlock(std::string l) : name(std::move(l)) {}

    std::string name;
    std::vector<RVInstPtr> instructions;
    std::vector<Ptr> preds;  // 前驱块列表
    std::vector<Ptr> succs;  // 后继块列表
    BlockLiveInfo live_info;
    std::weak_ptr<RVFunction> function;  // 所属函数
};

}  // namespace backend::riscv

#endif
