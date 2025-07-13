#include <cstddef>
#include <memory>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/mod.hpp"
#include "ir/value.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
namespace opt::pass {
struct ValueStatus {
    enum Status { BOT, CONST, TOP };
    Status status;
    std::shared_ptr<ir::Constant> value;

    bool operator!=(ValueStatus &other) const {
        if (status != other.status) return true;
        if (status != CONST) return false;
        if (std::dynamic_pointer_cast<ir::ConstantInt>(value))
            return std::dynamic_pointer_cast<ir::ConstantInt>(value) !=
                   std::dynamic_pointer_cast<ir::ConstantInt>(other.value);
        if (std::dynamic_pointer_cast<ir::ConstantFloat>(value))
            return std::dynamic_pointer_cast<ir::ConstantFloat>(value) !=
                   std::dynamic_pointer_cast<ir::ConstantFloat>(other.value);

        return false;
    }

    void operator^=(ValueStatus &other) {
        if ((status == TOP && other.status != TOP) || (status == CONST && other.status == BOT)) {
            status = other.status;
            value = other.value;
        } else if (status == other.status && status == CONST) {
            if (std::dynamic_pointer_cast<ir::ConstantInt>(value)) {
                if (std::dynamic_pointer_cast<ir::ConstantInt>(value) !=
                    std::dynamic_pointer_cast<ir::ConstantInt>(other.value)) {
                    status = BOT;
                    value = nullptr;
                }
            } else if (std::dynamic_pointer_cast<ir::ConstantFloat>(value)) {
                // There may be precision errors
                if (std::dynamic_pointer_cast<ir::ConstantFloat>(value) !=
                    std::dynamic_pointer_cast<ir::ConstantFloat>(other.value)) {
                    status = BOT;
                    value = nullptr;
                }
            }
        }
    }
};

static std::unordered_map<std::shared_ptr<ir::Value>, ValueStatus> value_map;
static std::set<std::pair<std::shared_ptr<ir::BasicBlock>, std::shared_ptr<ir::BasicBlock>>> marked;
static std::vector<std::pair<std::shared_ptr<ir::BasicBlock>, std::shared_ptr<ir::BasicBlock>>> cfg_worklist;
static std::vector<std::shared_ptr<ir::Instruction>> ssa_worklist;

static ValueStatus pre_status;
static ValueStatus cur_status;
static std::shared_ptr<ir::BasicBlock> cur_block;
static std::shared_ptr<ir::Instruction> cur_inst;

static void travel_function(std::shared_ptr<ir::Function> func);
static void process_inst(std::shared_ptr<ir::Instruction> inst);
static void substitute_constant(std::shared_ptr<ir::Function> func);

void SparseConditionalConstantPropagation::run(ir::Module *module) {
    module->for_each_func([](auto &func) { travel_function(func); });
}

static void travel_function(std::shared_ptr<ir::Function> func) {
    value_map.clear();
    marked.clear();
    cfg_worklist.clear();
    ssa_worklist.clear();

    cfg_worklist.push_back({nullptr, func->entry_block()});

    func->for_each_block(
        [&](auto &block) { block->for_each_instruction([&](auto &inst) { value_map[inst] = {ValueStatus::TOP}; }); });

    size_t i = 0, j = 0;
    while (i < cfg_worklist.size() || j < ssa_worklist.size()) {
        while (i < cfg_worklist.size()) {
            auto [pre_block, block] = cfg_worklist[i++];

            if (marked.count({pre_block, block})) continue;
            marked.insert({pre_block, block});

            for (auto &inst : block->get_instructions_ref()) {
                process_inst(inst);
            }
        }
        while (j < ssa_worklist.size()) {
            auto inst = ssa_worklist[j++];
            auto block = inst->get_parent_block().lock();
            if (block->get_predecessors_ref().empty()) {
                process_inst(inst);
                continue;
            }
            for (auto &pre_block : block->get_predecessors_ref()) {
                if (marked.count({pre_block.lock(), block})) {
                    process_inst(inst);
                }
            }
        }
    }
    substitute_constant(func);
}

static void process_phi(std::shared_ptr<ir::Phi> phi) {
    for (size_t i = 0; i < phi->get_operands_ref().size(); i += 2) {
        auto pre_block = std::dynamic_pointer_cast<ir::BasicBlock>(phi->get_operands_ref()[i + 1]);
        if (marked.count({pre_block, cur_block})) {
            auto op = phi->get_operands_ref()[i];
            auto op_status = value_map[op];
            cur_status ^= op_status;
        }
    }
}

static void process_br(std::shared_ptr<ir::Br> br) {
    if (!br->is_cond_branch()) {
        auto jump_block = std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref()[0]);
        cfg_worklist.push_back({cur_block, jump_block});
        return;
    }

    auto cond = br->get_operands_ref()[0];
    auto true_block = std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref()[1]);
    auto false_block = std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref()[2]);

    if (value_map.find(cond) != value_map.end()) {
        cond = value_map[cond].value;  // Retrieve cond from value_map
        if (auto const_int = std::dynamic_pointer_cast<ir::ConstantInt>(cond)) {
            cfg_worklist.push_back({cur_block, const_int->get_val() ? true_block : false_block});
        } else if (auto const_float = std::dynamic_pointer_cast<ir::ConstantFloat>(cond)) {
            cfg_worklist.push_back({cur_block, const_float->get_val() != 0.0F ? true_block : false_block});
        } else {
            cfg_worklist.push_back({cur_block, true_block});
            cfg_worklist.push_back({cur_block, false_block});
        }
    } else {
        cfg_worklist.push_back({cur_block, true_block});
        cfg_worklist.push_back({cur_block, false_block});
    }
}

static void process_foldable(std::shared_ptr<ir::Instruction> inst) {}

static void process_inst(std::shared_ptr<ir::Instruction> inst) {
    cur_inst = inst;
    cur_block = inst->get_parent_block().lock();
    pre_status = value_map[inst];
    cur_status = pre_status;

    if (auto phi = std::dynamic_pointer_cast<ir::Phi>(inst))
        process_phi(phi);
    else if (auto br = std::dynamic_pointer_cast<ir::Br>(inst))
        process_br(br);
    else if (inst->is_binary() || inst->is_conversion())
        process_foldable(inst);
    else
        cur_status = {ValueStatus::BOT, nullptr};

    if (cur_status != pre_status) {
        value_map[inst] = cur_status;
        for (auto &user : inst->get_users_ref())
            if (auto instr = std::dynamic_pointer_cast<ir::Instruction>(user.lock())) ssa_worklist.push_back(instr);
        if (cur_status.status == ValueStatus::CONST) {
            util::substitute(inst, cur_status.value);
        }
    }
}

void substitute_constant(std::shared_ptr<ir::Function> func) {}

}  // namespace opt::pass
