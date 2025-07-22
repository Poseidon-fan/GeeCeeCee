// Note: this pass disables `LoopAnalyzation` pass, because it will change the loop structure
// TODO(Xingkun): keep loop relation when canonicalizing

#include <memory>

#include "ir/value.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"
#include "util.hpp"

namespace opt::pass {

static void canonicalize_pre_header(std::shared_ptr<ir::opt_support::LoopInfo> loop);
static void canonicalize_latch(std::shared_ptr<ir::opt_support::LoopInfo> loop);
static void canonicalize_exit(std::shared_ptr<ir::opt_support::LoopInfo> loop);

void LoopSimplification::run(ir::Module *module) {
    module->for_each_func([](auto &func) {
        for (const auto &loop : func->opt_info.loop_forest) {
            canonicalize_pre_header(loop);
            canonicalize_latch(loop);
            canonicalize_exit(loop);
            // std::cout << "\n\n\nloop: " << std::endl;
            // std::cout << "depth: " << loop->depth << std::endl;
            // std::cout << "header: " << loop->header->get_name() << std::endl;
            // for (auto &block : loop->blocks) {
            //     std::cout << "block: " << block->get_name() << std::endl;
            // }
            // std::cout << "\n";
            // for (auto &latch : loop->latches) {
            //     std::cout << "latch: " << latch->get_name() << std::endl;
            // }
            // std::cout << "\n";
            // for (auto &exit : loop->exits) {
            //     std::cout << "exit: " << exit->get_name() << std::endl;
            // }
            // std::cout << "\n";
            // for (auto &exit : loop->exitings) {
            //     std::cout << "exiting: " << exit->get_name() << std::endl;
            // }
            // std::cout << "\n";
            // for (auto &entering : loop->enterings) {
            //     std::cout << "entering: " << entering->get_name() << std::endl;
            // }
            // std::cout << "\n";
            // if (loop->pre_header) {
            //     std::cout << "pre_header: " << loop->pre_header->get_name() << std::endl;
            // }
            // std::cout << "\n";
        }
    });
}

static void canonicalize_pre_header(std::shared_ptr<ir::opt_support::LoopInfo> loop) {
    if (loop->enterings.empty()) {
        // TODO(Xingkun): dead loop, should be deleted
        auto function = loop->header->get_parent_func().lock();
        auto pre_header = std::make_shared<ir::BasicBlock>(function, gen_block_name());
        function->add_basic_blocks({pre_header});
        pre_header->add_instructions({ir::Br::create(pre_header, loop->header, gen_local_var_name())});
        loop->pre_header = pre_header;
        loop->header->opt_info.predecessors.push_back(pre_header);
        return;
    }
    if (loop->enterings.size() == 1) {
        // TODO(Xingkun): if to hold pure pre-header/
        loop->pre_header = *loop->enterings.begin();
        return;
    }

    auto function = loop->header->get_parent_func().lock();
    auto pre_header = std::make_shared<ir::BasicBlock>(function, gen_block_name());
    if (auto parent_loop = loop->parent.lock()) parent_loop->blocks.push_back(pre_header);
    // redirect all entering blocks to the new pre-header
    for (const auto &entering : loop->enterings) {
        util::redirect(entering, loop->header, pre_header);
    }
    // TODO(Xingkun): keep phi rel and insert br from pre-header to header
}

static void canonicalize_latch(std::shared_ptr<ir::opt_support::LoopInfo> loop) {}

static void canonicalize_exit(std::shared_ptr<ir::opt_support::LoopInfo> loop) {}

}  // namespace opt::pass
