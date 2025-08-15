#include <cstddef>
#include <memory>
#include <queue>
#include <vector>

#include "ir/mod.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {

static std::queue<std::shared_ptr<ir::Getelementptr>> work_list;

static void collect_target_geps(ir::Module *module);
static void split(std::shared_ptr<ir::Getelementptr> gep);

bool GepSplitting::run(ir::Module *module) {
    logger::INFO("Running GepSplitting...");
    collect_target_geps(module);
    while (!work_list.empty()) {
        auto gep = work_list.front();
        work_list.pop();
        split(gep);
    }
    return false;
}

static void collect_target_geps(ir::Module *module) {
    module->for_each_func([](auto &function) {
        function->for_each_block([](auto &block) {
            block->for_each_instruction([](auto &inst) {
                if (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(inst)) {
                    if (gep->get_indexes().size() > 2) work_list.push(gep);
                }
            });
        });
    });
}

static void split(std::shared_ptr<ir::Getelementptr> gep) {
    auto indexes = gep->get_indexes();
    auto ptr = gep->base_ptr();
    auto parent_block = gep->get_parent_block().lock();
    auto pos = gep;
    std::vector<std::shared_ptr<ir::Value>> pre_indexes;
    pre_indexes.push_back(indexes[0]);
    pre_indexes.push_back(indexes[1]);
    auto pre_offset = ir::Getelementptr::create(parent_block, ptr, pre_indexes, gen_local_var_name());
    parent_block->add_instruction(std::next(pos->node), pre_offset);

    pos = pre_offset;
    ptr = pre_offset;

    for (size_t i = 2; i < indexes.size(); ++i) {
        auto next_gep =
            ir::Getelementptr::create(parent_block,
                                      ptr,
                                      {std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0), indexes[i]},
                                      gen_local_var_name());
        parent_block->add_instruction(std::next(pos->node), next_gep);
        pos = next_gep;
        ptr = next_gep;
    }
    util::substitute(gep, pos);
}

}  // namespace opt::pass
