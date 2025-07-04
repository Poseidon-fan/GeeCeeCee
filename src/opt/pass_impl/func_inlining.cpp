#include <memory>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/value.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {

static std::unordered_map<std::shared_ptr<ir::Function>, std::unordered_set<std::shared_ptr<ir::Function>>> callee_rel;
static std::unordered_map<std::shared_ptr<ir::Function>, std::unordered_set<std::shared_ptr<ir::Function>>> caller_rel;
static std::queue<std::shared_ptr<ir::Function>> inline_worklist;

static void build_call_graph(ir::Module *module);
static void collect_worklist(ir::Module *module);
static void inline_one_function(std::shared_ptr<ir::Function> callee);
static void substitute_call(std::shared_ptr<ir::Call> call);

void FunctionInlining::run(ir::Module *module) {
    build_call_graph(module);
    collect_worklist(module);
}

static void build_call_graph(ir::Module *module) {
    caller_rel.clear();
    callee_rel.clear();
    module->for_each_func([](auto &caller) {
        if (callee_rel.find(caller) == callee_rel.end()) {
            callee_rel[caller] = {};
        }
        caller->for_each_block([&](auto &block) {
            block->for_each_instruction([&](auto &instruction) {
                if (instruction->is_type(ir::Instruction::InstructionType::CALL)) {
                    auto callee = std::dynamic_pointer_cast<ir::Call>(instruction)->get_function();
                    if (ir::Function::is_lib(callee)) return;
                    if (caller_rel.find(callee) == caller_rel.end()) caller_rel[callee] = {};
                    if (caller_rel[callee].find(caller) == caller_rel[callee].end()) caller_rel[callee].insert(caller);
                    if (callee_rel[caller].find(callee) == callee_rel[caller].end()) callee_rel[caller].insert(callee);
                }
            });
        });
    });
}

static void collect_worklist(ir::Module *module) {
    module->for_each_func([](auto &function) {
        if (function->is_main()) return;
        for (auto &callee : callee_rel[function]) {
            // TODO(Xingkun): here, if function call other user function, reject to inline.
            // but could be optimized later, just determine if is recursive call
            if (!ir::Function::is_lib(callee)) return;
        }
        inline_worklist.push(function);
    });
}

static void inline_one_function(std::shared_ptr<ir::Function> callee) {
    std::vector<std::shared_ptr<ir::Call>> call_sites;
    // collect call sites
    if (caller_rel.find(callee) != caller_rel.end() && !caller_rel[callee].empty()) {
        for (const auto &caller : caller_rel[callee]) {
            caller->for_each_block([&](auto &block) {
                block->for_each_instruction([&](auto &inst) {
                    if (inst->is_type(ir::Instruction::InstructionType::CALL)) {
                        auto call = std::dynamic_pointer_cast<ir::Call>(inst);
                        if (call->get_function() == callee) {
                            call_sites.push_back(call);
                        }
                    }
                });
            });
        }
    }

    for (auto &call : call_sites) {
        substitute_call(call);
    }

    for (const auto &caller : caller_rel[callee]) {
        callee_rel[caller].erase(callee);
        callee_rel[caller].insert(callee_rel[callee].begin(), callee_rel[callee].end());
    }
}

static void substitute_call(std::shared_ptr<ir::Call> call) {
    auto cur_block = call->get_parent_block().lock();
    auto cur_function = cur_block->get_parent_func().lock();
    auto callee = call->get_function();
    auto ret_type = callee->get_return_type();

    auto next_block = std::make_shared<ir::BasicBlock>(cur_function, gen_block_name());
    cur_function->add_basic_block(std::next(cur_block->node), next_block);

    // spilte block
    auto &instructions = cur_block->get_instructions_ref();
    bool split_point = false;
    for (auto it = instructions.begin(); it != instructions.end();) {
        if (!split_point && *it == call) {
            split_point = true;
            it++;
            continue;
        }
        if (split_point) {
            it = util::remove_instruction(*it);
            next_block->add_instruction(next_block->get_instructions_ref().end(), *it);
            (*it)->set_parent_block(next_block);
        }
    }

    // Update PHI instructions in successor blocks to reflect the new control flow
    // When we split the current block, we need to update any PHI instructions in successor blocks
    // that reference the current block to now reference the new block (next_block)
    for (auto &weak_successor : cur_block->get_successors_ref()) {
        auto successor = weak_successor.lock();
        for (auto &inst : successor->get_instructions_ref()) {
            if (inst->is_type(ir::Instruction::InstructionType::PHI) && contains(inst->get_operands_ref(), cur_block)) {
                util::substitute_operand(inst, cur_block, next_block);
            }
        }
    }

    next_block->add_successors(cur_block->get_successors_ref());
    for (auto &weak_successor : cur_block->get_successors_ref()) {
        auto successor = weak_successor.lock();
        auto pre_blocks = successor->get_predecessors();
        for (auto it = pre_blocks.begin(); it != pre_blocks.end();) {
            if ((*it).lock() == cur_block) {
                it = successor->get_predecessors_ref().erase(it);
                successor->add_predecessors({next_block});
            }
        }
    }
    cur_block->clear_successors();
}

}  // namespace opt::pass
