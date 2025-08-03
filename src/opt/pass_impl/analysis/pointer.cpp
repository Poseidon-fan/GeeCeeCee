#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/support.hpp"
#include "ir/value.hpp"
#include "opt/pass.hpp"

namespace opt::pass {

static ir::opt_support::PointerBaseInfo *pointer_base_info;

static std::unordered_map<std::shared_ptr<ir::Value>, std::vector<std::shared_ptr<ir::Instruction>>> graph;
static std::unordered_map<std::shared_ptr<ir::Value>, int> degree;

static void analyze_func(std::shared_ptr<ir::Function> func);

bool PointerBaseAnalyzation::run(ir::Module *module) {
    pointer_base_info = &module->opt_info.pointer_base_info;
    pointer_base_info->clear();
    module->for_each_func([](auto &func) { analyze_func(func); });
    return false;
}

static void analyze_func(std::shared_ptr<ir::Function> func) {
    graph.clear();
    degree.clear();

    for (auto &block : func->get_basic_blocks_ref()) {
        for (auto &inst : block->get_instructions_ref()) {
            if (!inst->get_type()->is_pointer_ty()) continue;
            if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(inst)) {
                graph[gep->base_ptr()].push_back(gep);
                degree[gep] = 1;
            } else if (auto bitcast = std::dynamic_pointer_cast<ir::Bitcast>(inst)) {
                graph[bitcast->val()].push_back(bitcast);
                degree[bitcast] = 1;
            } else if (auto phi = std::dynamic_pointer_cast<ir::Phi>(inst)) {
                degree[phi] = static_cast<int>(phi->get_operands_ref().size()) / 2;
                for (auto) }
        }
    }
}

}  // namespace opt::pass
