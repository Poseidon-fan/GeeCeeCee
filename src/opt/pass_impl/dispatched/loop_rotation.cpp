#include <memory>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/value.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"

namespace opt::pass {
struct SimpleLoopInfo {
    std::shared_ptr<ir::BasicBlock> header;
    std::shared_ptr<ir::BasicBlock> latch;
};

static std::vector<SimpleLoopInfo> simple_loops;

static bool rotate(std::shared_ptr<ir::Function> func);
static void clear_phi(std::shared_ptr<ir::Function> func);
static void collect_simple_loops(std::shared_ptr<ir::Function> func);

void LoopRotation::run(ir::Module *module) {
    module->for_each_func([](auto &func) {
        clear_phi(func);
        while (rotate(func)) {
            clear_phi(func);
        }
    });
}

static bool rotate(std::shared_ptr<ir::Function> func) {
    collect_simple_loops(func);
    bool modified = false;
    for (auto loop : simple_loops) {
        if (loop.header == loop.latch) continue;
        if (std::any_of(loop.header->get_instructions_ref().begin(),
                        loop.header->get_instructions_ref().end(),
                        [](const auto &inst) { return inst->is_type(ir::Instruction::InstructionType::CALL); }))
            continue;
        auto &succ = loop.latch->opt_info.successors;
        if (succ.size() != 1 || succ.front().lock() != loop.header) continue;
        auto &header_succ = loop.header->opt_info.successors;
        if (header_succ.size() != 2) continue;

        std::shared_ptr<ir::BasicBlock> phi_loc;
        for (auto &bb : header_succ) {
            if (loop.header->opt_info.dominates(bb.lock()) && bb.lock()->opt_info.dominates(loop.latch))
                phi_loc = bb.lock();
        }
        if (!phi_loc) continue;

        // TODO
    }
}

static void clear_phi(std::shared_ptr<ir::Function> func) {
    func->for_each_block([](auto &block) {
        auto instructions = block->get_instructions();
        for (auto inst : instructions) {
            if (auto phi = std::dynamic_pointer_cast<ir::Phi>(inst)) {
                if (phi->get_operands_ref().size() == 2) {
                    util::substitute(phi, phi->get_operands_ref()[0]);
                }
            }
        }
    });
}

static void collect_simple_loops(std::shared_ptr<ir::Function> func) {
    simple_loops.clear();
    for (auto &block : func->get_basic_blocks_ref()) {
        auto tail_inst = block->tail_instruction();
        auto br = std::dynamic_pointer_cast<ir::Br>(tail_inst);
        if (!br || br->is_cond_branch()) continue;

        auto header = std::dynamic_pointer_cast<ir::BasicBlock>(br->get_operands_ref()[1]);
        if (header == block) continue;
        if (!header->get_instructions_ref().front()->is_type(ir::Instruction::InstructionType::PHI)) continue;
        if (header->opt_info.dominates(block)) simple_loops.push_back({header, block});
    }
}
}  // namespace opt::pass
