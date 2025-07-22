#ifndef GEECEECEE_RV_BASIC_BLOCK_HPP
#define GEECEECEE_RV_BASIC_BLOCK_HPP

#pragma once
#include <string>
#include <unordered_set>
#include <vector>

#include "linked_hash_map.hpp"
#include "rv_instruction.hpp"
#include "rv_operand.hpp"

namespace backend::riscv {

class RVFunction;  // Forward declaration

// 活跃信息结构体
struct BlockLiveInfo {
    std::unordered_set<RVReg*> live_use;
    std::unordered_set<RVReg*> live_def;
    std::unordered_set<RVReg*> live_in;
    std::unordered_set<RVReg*> live_out;
};

class RVBasicBlock {
public:
    using Ptr = RVBasicBlock*;
    explicit RVBasicBlock(std::string l);
    ~RVBasicBlock();

    // 指令相关方法
    void add_inst(RVInstruction* inst);
    std::vector<RVInstruction*>& get_insts() { return instructions; }
    void delete_all_insts();
    void delete_all_operands();
    void delete_all_virtual_registers();

    // 前驱和后继块相关方法
    void add_pred(RVBasicBlock* block);
    void add_succ(RVBasicBlock* block);
    const std::unordered_set<RVBasicBlock*>& get_preds() const { return preds; }
    const std::unordered_set<RVBasicBlock*>& get_succs() const { return succs; }

    // 获取基本块名称/标签
    const std::string& get_name() const { return name; }
    void set_name(const std::string& label) { name = label; }

    // 创建标签操作数
    RVLabel* get_label() const;

    // 输出方法
    std::string to_string() const;  // label:\n  inst\n  inst\n
    std::string dump() const;       // 与Java版本匹配的dump方法

    // 活跃信息相关接口
    BlockLiveInfo& get_live_info() { return live_info; }
    const BlockLiveInfo& get_live_info() const { return live_info; }
    void set_live_info(const BlockLiveInfo& info) { live_info = info; }

    // 函数对象管理
    void set_function(RVFunction* func);
    RVFunction* get_function() const;

private:
    std::string name;
    std::vector<RVInstruction*> instructions;
    std::unordered_set<RVBasicBlock*> preds;  // 前驱块列表
    std::unordered_set<RVBasicBlock*> succs;  // 后继块列表
    BlockLiveInfo live_info;
    RVFunction* function = nullptr;  // 所属函数
};

}  // namespace backend::riscv

#endif
