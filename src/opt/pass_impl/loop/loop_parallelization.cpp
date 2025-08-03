#include <algorithm>
#include <cassert>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ir/instruction.hpp"
#include "ir/support.hpp"
#include "ir/value.hpp"
#include "log.hpp"
#include "opt/opt_util.hpp"
#include "opt/pass.hpp"

namespace opt::pass {

using SCEVExpr = ir::opt_support::SCEVExpr;
using SCEVInfo = ir::opt_support::SCEVInfo;
using LoopInfo = ir::opt_support::LoopInfo;

// LoopParallelization class is already defined in pass.hpp via COMMON_PASS macro

// 静态变量定义
static std::shared_ptr<ir::ICmp> indvar_cmp = nullptr;
static int init = 0;
static int step = 0;
static SCEVInfo *scev_info = nullptr;
static std::shared_ptr<ir::Instruction> indvar = nullptr;
static std::unordered_map<std::shared_ptr<ir::Value>, int> payload;
static std::unordered_set<std::shared_ptr<ir::Value>> in_payload;
static std::unordered_set<std::shared_ptr<ir::Value>> out_payload;
static std::unordered_map<std::shared_ptr<ir::Phi>,
                          std::vector<std::pair<std::shared_ptr<ir::Instruction>, std::shared_ptr<ir::Value>>>>
    rec_map;
static int total_size = 0;
static ir::Module *module = nullptr;
static std::shared_ptr<ir::Function> loop_parallel_for = nullptr;
static std::shared_ptr<ir::Function> reduce_add_i32 = nullptr;
static std::shared_ptr<ir::Function> reduce_add_f32 = nullptr;
static int id = -1;

// 静态函数声明
static std::shared_ptr<ir::Function> get_loop_parallel_func_lib();
static std::shared_ptr<ir::Function> get_reduce_add_i32_func_lib();
static std::shared_ptr<ir::Function> get_reduce_add_f32_func_lib();
static std::string get_parallel_body_name();
static std::string get_parallel_payload_name();
static void run_on_func(std::shared_ptr<ir::Function> function);
static void try_parallel_loop(std::shared_ptr<LoopInfo> loop);
static void insert_payload(std::shared_ptr<ir::Value> value,
                           std::unordered_set<std::shared_ptr<ir::Value>> &payloadSet);
static bool can_transform(std::shared_ptr<LoopInfo> loop);
static bool get_rec_phi(std::shared_ptr<ir::Phi> phi,
                        std::shared_ptr<LoopInfo> curLoop,
                        std::shared_ptr<ir::Phi> val,
                        std::shared_ptr<ir::Phi> out);
static std::shared_ptr<ir::Value> get_base_addr(std::shared_ptr<ir::Value> inst);

// 静态工具函数：只在本文件内部使用
static void swap_icmp_operands(const std::shared_ptr<ir::ICmp> &icmp) {
    std::swap(icmp->get_operands_ref()[0], icmp->get_operands_ref()[1]);
    icmp->set_cmp_type(~icmp->get_cmp_type());
}

std::shared_ptr<ir::Function> get_loop_parallel_func_lib() {
    if (loop_parallel_for != nullptr) return loop_parallel_for;

    // 创建GCCParallelFor函数
    auto func_type = ir::FunctionType::get(ir::VoidType::get(),
                                           std::vector<std::shared_ptr<ir::Type>>{
                                               ir::IntegerType::get(32),                      // beg
                                               ir::IntegerType::get(32),                      // end
                                               ir::PointerType::get(ir::IntegerType::get(8))  // payload
                                           });

    loop_parallel_for = std::make_shared<ir::Function>(func_type, "GCCParallelFor");
    // module->add_function(loop_parallel_for);
    return loop_parallel_for;
}

std::shared_ptr<ir::Function> get_reduce_add_i32_func_lib() {
    if (reduce_add_i32 != nullptr) return reduce_add_i32;

    auto func_type = ir::FunctionType::get(ir::VoidType::get(),
                                           std::vector<std::shared_ptr<ir::Type>>{
                                               ir::PointerType::get(ir::IntegerType::get(32)),  // ptr
                                               ir::IntegerType::get(32)                         // val
                                           });

    reduce_add_i32 = std::make_shared<ir::Function>(func_type, "GCCReduceAddI32");
    module->add_function(reduce_add_i32);
    return reduce_add_i32;
}

std::shared_ptr<ir::Function> get_reduce_add_f32_func_lib() {
    if (reduce_add_f32 != nullptr) return reduce_add_f32;

    auto func_type = ir::FunctionType::get(ir::VoidType::get(),
                                           std::vector<std::shared_ptr<ir::Type>>{
                                               ir::PointerType::get(ir::FloatType::get()),  // ptr
                                               ir::FloatType::get()                         // val
                                           });

    reduce_add_f32 = std::make_shared<ir::Function>(func_type, "GCCReduceAddF32");
    module->add_function(reduce_add_f32);
    return reduce_add_f32;
}

std::string get_parallel_body_name() { return "GCC_parallel_body_" + std::to_string(id); }

std::string get_parallel_payload_name() { return "GCC_parallel_body_payload_" + std::to_string(id); }

bool LoopParallelization::run(ir::Module *module) {
    logger::INFO("Running LoopParallelization...");
    ::opt::pass::module = module;

    // 只处理main函数
    for (const auto &func : module->get_functions_ref()) {
        if (func->get_name() != "@main") continue;
        run_on_func(func);
        break;
    }
    std::cout << "module: " << module->to_string() << std::endl;
    return false;  // 返回false表示没有进行任何转换
}

void run_on_func(std::shared_ptr<ir::Function> function) {
    // 对应Java代码中的runOnFunc方法
    // 前置条件：需要确保以下pass已经运行：
    // 1. ScalarEvolutionAnalyzation - 提供SCEV信息
    // 2. InductionVariableAnalyzation - 提供归纳变量信息
    // 3. TripCountAnalyzation - 提供trip_count信息
    scev_info = &module->opt_info.scev_info;

    // 获取循环信息
    auto &loop_forest = function->opt_info.loop_forest;
    std::vector<std::shared_ptr<LoopInfo>> loops;

    // 收集所有顶层循环
    for (auto it = loop_forest.begin(); it != loop_forest.end(); ++it) {
        loops.push_back(*it);
    }

    // 按支配深度排序
    std::sort(loops.begin(), loops.end(), [](const std::shared_ptr<LoopInfo> &a, const std::shared_ptr<LoopInfo> &b) {
        return a->header->opt_info.dominance_depth.value() < b->header->opt_info.dominance_depth.value();
    });

    // 尝试并行化每个循环
    for (auto &loop : loops) {
        try_parallel_loop(loop);
    }
    // std::cout << function->to_string() << std::endl;
}

void try_parallel_loop(std::shared_ptr<LoopInfo> loop) {
    if (!can_transform(loop)) {
        // 递归处理子循环
        for (auto &child : loop->children) {
            try_parallel_loop(child);
        }
        return;
    }

    // 开始并行化转换
    id++;

    // 创建并行函数
    auto loop_func = std::make_shared<ir::Function>(ir::FunctionType::get(ir::VoidType::get(),
                                                                          std::vector<std::shared_ptr<ir::Type>>{
                                                                              ir::IntegerType::get(32),  // beg
                                                                              ir::IntegerType::get(32)   // end
                                                                          }),
                                                    get_parallel_body_name());
    module->add_function(loop_func);

    // 设置并行循环体标记
    loop_func->opt_info.is_parallel_loop_body = true;

    // 清空payload信息
    payload.clear();
    in_payload.clear();
    out_payload.clear();
    total_size = 0;

    // 收集循环中使用的变量
    std::vector<std::shared_ptr<ir::BasicBlock>> blocks;
    for (auto &block : loop->blocks) {
        blocks.push_back(block);
    }

    // 将循环中使用的不在循环中定义的变量加入payload
    for (auto &bb : blocks) {
        for (auto &inst : bb->get_instructions_ref()) {
            for (auto &operand : inst->get_operands_ref()) {
                if (auto instr = std::dynamic_pointer_cast<ir::Instruction>(operand)) {
                    bool found = false;
                    for (auto &block : blocks) {
                        if (instr->get_parent_block().lock() == block) {
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        insert_payload(operand, in_payload);
                    }
                }
            }
        }
    }

    // 将外部使用的归纳变量加入payload
    for (auto &v : rec_map) {
        insert_payload(v.first, out_payload);
    }

    // 创建payload全局变量
    auto payload_array_type = ir::ArrayType::get(ir::IntegerType::get(32), total_size / 4);
    auto payload_type = ir::PointerType::get(payload_array_type);
    auto payload_init = ir::get_zero(payload_array_type);
    auto payload_var =
        std::make_shared<ir::GlobalVariable>(payload_type, payload_init, false, get_parallel_payload_name());
    std::cout << "payload_var: " << payload_var->to_string() << std::endl;
    module->add_global_variables({payload_var});

    std::vector<std::shared_ptr<ir::Argument>> arguments;

    auto beg = std::make_shared<ir::Argument>(ir::IntegerType::get(32), loop_func, gen_local_var_name());
    arguments.push_back(beg);

    auto end = std::make_shared<ir::Argument>(ir::IntegerType::get(32), loop_func, gen_local_var_name());
    arguments.push_back(end);

    loop_func->set_arguments(std::move(arguments));

    auto func_entry = std::make_shared<ir::BasicBlock>(loop_func, loop_func->get_name() + "_entry");

    auto func_ret = std::make_shared<ir::BasicBlock>(loop_func, loop_func->get_name() + "_ret");
    loop_func->add_basic_blocks({func_entry, func_ret});
    // std::cout << "loop_func: " << loop_func->to_string() << std::endl;
    //  在第236行之前添加
    // std::cout << "Original loop before cloning:" << std::endl;
    // for (auto &block : loop->blocks) {
    //     std::cout << block->to_string() << std::endl;
    // }

    auto info = loop->clone_and_info();

    auto clone_loop = info->cpy;

    for (auto &block : clone_loop->blocks) {
        block->set_parent_func(loop_func);
        loop_func->add_basic_block(loop_func->get_basic_blocks_ref().end(), block);
    }
    // std::cout << "loop_func: " << loop_func->to_string() << std::endl;

    auto pre_header = loop->pre_header;
    for (auto &inst : clone_loop->header->get_instructions_ref()) {
        if (auto phi = std::dynamic_pointer_cast<ir::Phi>(inst)) {
            // 使用opt::util::substitute_operand替换phi的前驱块
            for (size_t i = 0; i < phi->get_operands_ref().size(); i += 2) {
                if (i + 1 < phi->get_operands_ref().size() && phi->get_operands_ref()[i + 1] == pre_header) {
                    opt::util::substitute_operand(phi, i + 1, func_entry);
                }
            }
        }
    }

    auto reflect_indvar = std::dynamic_pointer_cast<ir::Phi>(info->get_reflected_value(indvar));

    // 使用opt::util::substitute_operand替换phi在funcEntry处的值
    if (reflect_indvar) {
        for (size_t i = 0; i < reflect_indvar->get_operands_ref().size(); i += 2) {
            if (i + 1 < reflect_indvar->get_operands_ref().size() &&
                reflect_indvar->get_operands_ref()[i + 1] == func_entry) {
                opt::util::substitute_operand(reflect_indvar, i, beg);
            }
        }
    }

    auto reflect_icmp = std::dynamic_pointer_cast<ir::ICmp>(info->get_reflected_value(indvar_cmp));

    // 使用opt::util::substitute_operand替换icmp的第二个操作数
    if (reflect_icmp && reflect_icmp->get_operands_ref().size() >= 2) {
        opt::util::substitute_operand(reflect_icmp, 1, end);
    }

    auto terminator = clone_loop->header->tail_instruction();
    auto br = std::dynamic_pointer_cast<ir::Br>(terminator);

    if (br) {
        auto exit_block = *loop->exits.begin();
        opt::util::substitute_operand(br, exit_block, func_ret);
    }

    for (auto &[rec, pair_list] : rec_map) {
        for (auto &pair : pair_list) {
            auto instruction = pair.first;

            auto inc = pair.second;

            auto reflect_inst = std::dynamic_pointer_cast<ir::Instruction>(info->get_reflected_value(instruction));

            auto reflect_inc = info->get_reflected_value(inc);

            auto block = reflect_inst->get_parent_block().lock();

            std::vector<std::shared_ptr<ir::Value>> offsets;

            auto zero_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            offsets.push_back(zero_const);

            auto offset_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), payload[rec] / 4);
            offsets.push_back(offset_const);

            auto ptr = ir::Getelementptr::create(block, payload_var, offsets);

            block->add_instruction(reflect_inst->node, ptr);

            auto atomic_add = ir::AtomicAdd::create(block, ptr, reflect_inc);

            block->add_instruction(reflect_inst->node, atomic_add);
        }
    }

    auto parent_func = loop->header->get_parent_func().lock();
    auto call_block = std::make_shared<ir::BasicBlock>(parent_func, gen_block_name() + "_exec_parallel");
    parent_func->add_basic_blocks({call_block});

    auto pre_header_terminator = pre_header->tail_instruction();
    if (pre_header_terminator) {
        pre_header->erase_instruction(pre_header_terminator->node);
    }

    auto jump_inst = ir::Br::create(pre_header, call_block, gen_local_var_name());
    pre_header->add_instruction(pre_header->get_instructions_ref().end(), jump_inst);

    for (auto &v : in_payload) {
        std::vector<std::shared_ptr<ir::Value>> offsets;

        auto zero_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
        offsets.push_back(zero_const);

        auto offset_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), payload[v] / 4);
        offsets.push_back(offset_const);

        std::shared_ptr<ir::Value> ptr = ir::Getelementptr::create(call_block, payload_var, offsets);

        if (v->get_type()->is_float_ty() || v->get_type()->is_pointer_ty()) {
            ptr = ir::Bitcast::create(call_block, ptr, ir::PointerType::get(v->get_type()));
        }

        auto store_inst = ir::Store::create(call_block, v, ptr, gen_local_var_name());
        call_block->add_instruction(call_block->get_instructions_ref().end(), store_inst);

        std::shared_ptr<ir::Value> ptr1 = ir::Getelementptr::create(func_entry, payload_var, offsets);

        if (v->get_type()->is_float_ty() || v->get_type()->is_pointer_ty()) {
            ptr1 = ir::Bitcast::create(func_entry, ptr1, ir::PointerType::get(v->get_type()));
        }

        auto load = ir::Load::create(func_entry, ptr1, gen_local_var_name());
        func_entry->add_instruction(func_entry->get_instructions_ref().end(), load);

        std::vector<std::shared_ptr<ir::Instruction>> replace_users;

        for (auto &weak_user : v->get_users_ref()) {
            if (auto user = weak_user.lock()) {
                if (auto user_inst = std::dynamic_pointer_cast<ir::Instruction>(user)) {
                    auto user_block = user_inst->get_parent_block().lock();
                    if (user_block && user_block->get_parent_func().lock() == loop_func) {
                        replace_users.push_back(user_inst);
                    }
                }
            }
        }

        for (auto &user : replace_users) {
            opt::util::substitute_operand(user, v, load);
        }
    }

    auto jump_to_header = ir::Br::create(func_entry, clone_loop->header, gen_local_var_name());
    func_entry->add_instruction(func_entry->get_instructions_ref().end(), jump_to_header);
    // std::cout << "func_entry: " << func_entry->to_string() << std::endl;

    for (auto &v : out_payload) {
        auto phi_v = std::dynamic_pointer_cast<ir::Phi>(v);
        if (!phi_v) continue;

        std::shared_ptr<ir::Value> h = nullptr;
        for (size_t i = 0; i < phi_v->get_operands_ref().size(); i += 2) {
            if (i + 1 < phi_v->get_operands_ref().size() && phi_v->get_operands_ref()[i + 1] == loop->header) {
                h = phi_v->get_operands_ref()[i];
                break;
            }
        }

        if (auto phi_h = std::dynamic_pointer_cast<ir::Phi>(h)) {
            std::shared_ptr<ir::Value> init = nullptr;
            for (size_t i = 0; i < phi_h->get_operands_ref().size(); i += 2) {
                if (i + 1 < phi_h->get_operands_ref().size() && phi_h->get_operands_ref()[i + 1] == loop->pre_header) {
                    init = phi_h->get_operands_ref()[i];
                    break;
                }
            }

            // 对应Java: if (init.equals(Constant.ConstantInt.get(0)) && loop.getDepth() == 1) continue;
            auto zero_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            if (init == zero_const && loop->depth == 1) continue;

            // 对应Java: ArrayList<Value> offsets = new ArrayList<>();
            std::vector<std::shared_ptr<ir::Value>> offsets;

            // 对应Java: offsets.add(Constant.ConstantInt.get(0));
            auto zero_offset = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            offsets.push_back(zero_offset);

            // 对应Java: offsets.add(Constant.ConstantInt.get(payLoad.get(v) / 4));
            auto offset_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), payload[v] / 4);
            offsets.push_back(offset_const);

            // 对应Java: Value ptr = new Instruction.GetElementPtr(callBlock, payloadVar, Type.BasicType.I32_TYPE, new
            // ArrayList<>(offsets));
            std::shared_ptr<ir::Value> ptr = ir::Getelementptr::create(call_block, payload_var, offsets);

            // 对应Java: new Instruction.Store(callBlock, init, ptr);
            auto store_inst = ir::Store::create(call_block, init, ptr, gen_local_var_name());
            call_block->add_instruction(call_block->get_instructions_ref().end(), store_inst);
        }
    }
    // 添加Call指令
    std::vector<std::shared_ptr<ir::Value>> args;

    auto init_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), init);
    args.push_back(init_const);

    auto src2 = indvar_cmp->get_operands_ref()[1];
    args.push_back(src2);

    args.push_back(loop_func);

    auto parallel_func = get_loop_parallel_func_lib();
    auto call_inst = ir::Call::create(call_block, parallel_func, args, gen_local_var_name());
    call_block->add_instruction(call_block->get_instructions_ref().end(), call_inst);

    for (auto &v : out_payload) {
        std::vector<std::shared_ptr<ir::Value>> offsets;

        auto zero_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
        offsets.push_back(zero_const);

        auto offset_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), payload[v] / 4);
        offsets.push_back(offset_const);

        std::shared_ptr<ir::Value> ptr1 = ir::Getelementptr::create(call_block, payload_var, offsets);

        auto load = ir::Load::create(call_block, ptr1, gen_local_var_name());
        call_block->add_instruction(call_block->get_instructions_ref().end(), load);

        auto lcssa = std::dynamic_pointer_cast<ir::Phi>(v);

        std::shared_ptr<ir::Value> rec = nullptr;
        for (size_t i = 0; i < lcssa->get_operands_ref().size(); i += 2) {
            if (i + 1 < lcssa->get_operands_ref().size() && lcssa->get_operands_ref()[i + 1] == loop->header) {
                rec = lcssa->get_operands_ref()[i];
                break;
            }
        }

        opt::util::substitute_operand(lcssa, rec, load);
    }

    auto exit_block = *loop->exits.begin();
    auto jump_to_exit = ir::Br::create(call_block, exit_block, gen_local_var_name());
    call_block->add_instruction(call_block->get_instructions_ref().end(), jump_to_exit);
    // std::cout << "call_block: " << call_block->to_string() << std::endl;
    auto ret_inst = ir::Ret::create(func_ret, gen_local_var_name());
    func_ret->add_instruction(func_ret->get_instructions_ref().end(), ret_inst);
    // std::cout << "func_ret: " << func_ret->to_string() << std::endl;
    // std::cout << "loop_func2: " << loop_func->to_string() << std::endl;
}

void insert_payload(std::shared_ptr<ir::Value> value, std::unordered_set<std::shared_ptr<ir::Value>> &payloadSet) {
    if (std::dynamic_pointer_cast<ir::Constant>(value)) return;
    if (value == indvar) return;
    if (payloadSet.count(value)) return;

    int size = value->get_type()->bits_num();
    if (size == 8 && total_size % 8 != 0) {
        total_size += 4;
    }

    payload[value] = total_size;
    total_size += size;
    payloadSet.insert(value);
}

bool can_transform(std::shared_ptr<LoopInfo> loop) {
    // 检查循环是否适合并行化

    // 检查循环次数 - 对应Java代码中的 tripCount 检查
    if (loop->trip_count.has_value() && loop->trip_count.value() < 16) {
        return false;  // 循环次数太少，不适合并行化
    }

    // 检查出口数量
    if (loop->exits.size() != 1) return false;

    // 检查出口块的前驱
    auto exit_block = *loop->exits.begin();
    auto pre_blocks = exit_block->opt_info.predecessors;
    if (pre_blocks.size() > 1 || pre_blocks[0].lock() != loop->header) return false;

    // 检查终止指令
    auto terminator = loop->header->tail_instruction();
    if (!terminator || !std::dynamic_pointer_cast<ir::Br>(terminator)) return false;

    auto branch = std::dynamic_pointer_cast<ir::Br>(terminator);
    // 对于条件分支，条件应该是第一个操作数
    auto cond = branch->is_cond_branch() ? branch->get_operands_ref()[0] : nullptr;
    if (!cond || !std::dynamic_pointer_cast<ir::ICmp>(cond)) return false;

    auto icmp = std::dynamic_pointer_cast<ir::ICmp>(cond);

    // 检查SCEV信息
    auto scev_expr = scev_info->query(icmp->get_operands_ref()[1]);
    if (scev_expr.has_value() && !std::dynamic_pointer_cast<ir::ConstantInt>(icmp->get_operands_ref()[1])) {
        swap_icmp_operands(icmp);
    }

    scev_expr = scev_info->query(icmp->get_operands_ref()[1]);
    if (scev_expr.has_value() && !std::dynamic_pointer_cast<ir::ConstantInt>(icmp->get_operands_ref()[1])) {
        return false;
    }

    scev_expr = scev_info->query(icmp->get_operands_ref()[0]);
    if (!scev_expr.has_value()) return false;

    auto src1 = icmp->get_operands_ref()[0];
    if (!std::dynamic_pointer_cast<ir::Instruction>(src1)) return false;

    indvar_cmp = icmp;
    auto phi = std::dynamic_pointer_cast<ir::Phi>(src1);
    if (!phi) return false;

    indvar = phi;

    // 检查SCEV表达式
    auto scev = scev_info->query(phi);
    if (!scev.has_value()) return false;

    auto scev_expr_ptr = scev.value();
    if (scev_expr_ptr->type != SCEVExpr::ADD_REC) return false;

    // 确保SCEV表达式属于当前循环
    if (scev_expr_ptr->loop.lock() != loop) {
        return false;  // SCEV表达式不属于当前循环
    }

    // 获取初始值和步长
    auto operands = scev_expr_ptr->operands();
    if (!operands.has_value() || operands.value().size() < 2) return false;

    auto init_expr = operands.value()[0];
    auto step_expr = operands.value()[1];

    if (init_expr->type != SCEVExpr::CONSTANT) return false;
    if (step_expr->type != SCEVExpr::CONSTANT) return false;

    auto init_val = init_expr->constant();
    auto step_val = step_expr->constant();

    if (!init_val.has_value() || !step_val.has_value()) return false;

    init = init_val.value();
    step = step_val.value();

    if (step != 1) return false;

    // 识别循环中的累加量
    rec_map.clear();

    // 检查LCSSA phi节点
    for (auto &exit_block : loop->exits) {
        for (auto &inst : exit_block->get_instructions_ref()) {
            auto phi_inst = std::dynamic_pointer_cast<ir::Phi>(inst);
            if (!phi_inst) continue;

            // 检查是否为LCSSA phi
            // LCSSA phi节点在循环出口处，用于保持SSA形式
            if (!phi_inst->is_lcssa) continue;

            rec_map[phi_inst] = std::vector<std::pair<std::shared_ptr<ir::Instruction>, std::shared_ptr<ir::Value>>>();

            // 获取循环头部的值
            auto val = util::get_phi_value(phi_inst, loop->header);
            auto rec_phi = std::dynamic_pointer_cast<ir::Phi>(val);
            if (!rec_phi) return false;

            // 检查用户数量
            if (rec_phi->get_users_ref().size() != 2) return false;

            // 获取latch的值
            auto latch = *loop->latches.begin();
            auto rec = util::get_phi_value(rec_phi, latch);

            // 检查是否为Add指令
            auto add_inst = std::dynamic_pointer_cast<ir::Add>(rec);
            if (add_inst) {
                auto op1 = add_inst->get_operands_ref()[0];
                auto op2 = add_inst->get_operands_ref()[1];

                if (op1 != rec_phi && op2 != rec_phi) return false;

                auto inc = (op1 == rec_phi) ? op2 : op1;
                rec_map[phi_inst].emplace_back(add_inst, inc);
            }
            // 检查是否为Sub指令
            else if (auto sub_inst = std::dynamic_pointer_cast<ir::Sub>(rec)) {
                auto op1 = sub_inst->get_operands_ref()[0];
                auto op2 = sub_inst->get_operands_ref()[1];

                if (op1 != rec_phi) return false;

                rec_map[phi_inst].emplace_back(sub_inst, op2);
            } else if (auto rec_phi2 = std::dynamic_pointer_cast<ir::Phi>(rec)) {
                // 处理嵌套循环的情况
                // 检查是否为LCSSA phi
                if (!rec_phi2->is_lcssa) return false;

                // 获取preheader的值
                auto parent_block = rec_phi2->get_parent_block().lock();
                if (!parent_block) return false;
                auto pre_blocks = parent_block->opt_info.predecessors;
                if (pre_blocks.empty()) return false;
                auto pre_block = pre_blocks[0].lock();
                if (!pre_block) return false;

                auto sub_val = util::get_phi_value(rec_phi2, pre_block);
                auto sub_phi = std::dynamic_pointer_cast<ir::Phi>(sub_val);
                if (!sub_phi) return false;

                // 获取子循环
                auto sub_parent_block = sub_phi->get_parent_block().lock();
                if (!sub_parent_block) return false;
                auto sub_loop = sub_parent_block->opt_info.loop.lock();
                if (!sub_loop) return false;

                if (!get_rec_phi(sub_phi, sub_loop, rec_phi, phi_inst)) return false;
            } else {
                return false;
            }
        }
    }

    // 循环独立性检查
    // 收集循环内所有的基地址
    std::unordered_map<std::shared_ptr<ir::Value>, int> load_store_map;

    // 遍历循环内的所有基本块
    for (auto &block : loop->blocks) {
        for (auto &inst : block->get_instructions_ref()) {
            // 跳过终止指令
            if (inst->is_type(ir::Instruction::InstructionType::RET) ||
                inst->is_type(ir::Instruction::InstructionType::BR)) {
                continue;
            }

            // 处理Load指令
            if (auto load_inst = std::dynamic_pointer_cast<ir::Load>(inst)) {
                auto ptr = load_inst->addr();
                auto base_addr = get_base_addr(ptr);
                load_store_map[base_addr] = load_store_map[base_addr] | 1;
            }
            // 处理Store指令
            else if (auto store_inst = std::dynamic_pointer_cast<ir::Store>(inst)) {
                auto ptr = store_inst->addr();
                auto base_addr = get_base_addr(ptr);
                load_store_map[base_addr] = load_store_map[base_addr] | 2;
            }
            // 检查其他指令是否有副作用
            else {
                // 指令级别的内容

                // if (inst->is_no_side_effect()) {
                //     return false;
                // }
                // auto parent_block = inst->get_parent_block().lock();
                // if (!parent_block) return false;
                // auto parent_func = parent_block->get_parent_func().lock();
                // if (!parent_func) return false;

                // if (parent_func->opt_info.has_side_effect) {
                //     return false;
                // }
            }
        }
    }

    // 检查是否有可以原子化的读写操作以及危险操作
    std::vector<std::pair<std::shared_ptr<ir::Load>, std::shared_ptr<ir::Store>>> work_list;

    for (auto &[key, value] : load_store_map) {
        if (value == 3) {  // 既有读又有写
            std::shared_ptr<ir::Load> load = nullptr;

            for (auto &block : loop->blocks) {
                for (auto &inst : block->get_instructions_ref()) {
                    // 处理Load指令
                    if (auto load_inst = std::dynamic_pointer_cast<ir::Load>(inst)) {
                        auto base_addr = get_base_addr(load_inst->addr());
                        if (base_addr == key) {
                            if (load != nullptr) return false;  // 多个load
                            load = load_inst;
                        }
                    }
                    // 处理Store指令
                    else if (auto store_inst = std::dynamic_pointer_cast<ir::Store>(inst)) {
                        auto base_addr = get_base_addr(store_inst->addr());
                        if (base_addr == key) {
                            if (load == nullptr) return false;  // 没有对应的load

                            // 检查load和store是否在同一基本块且地址相同
                            if (load->get_users_ref().size() == 1 && load->addr() == store_inst->addr() &&
                                load->get_parent_block().lock() == store_inst->get_parent_block().lock()) {
                                auto store_val = store_inst->val();
                                if (auto add_inst = std::dynamic_pointer_cast<ir::Add>(store_val)) {
                                    // 检查add指令的操作数是否包含load
                                    auto op1 = add_inst->get_operands_ref()[0];
                                    auto op2 = add_inst->get_operands_ref()[1];
                                    if ((op1 == load || op2 == load) && add_inst->get_users_ref().size() == 1) {
                                        work_list.emplace_back(load, store_inst);
                                        load = nullptr;
                                    } else {
                                        return false;
                                    }
                                } else {
                                    return false;
                                }
                            } else {
                                return false;
                            }
                        }
                    }
                }
            }
            if (load != nullptr) return false;  // 还有未配对的load
        } else if (value == 2) {
            // 只有写操作，检查是否为原子操作
            // 如果只有写操作，需要确保是原子操作才能并行化
            continue;
        }
    }

    // 将存储操作转化成原子指令
    for (auto &[load, store] : work_list) {
        auto load_inst = load;
        auto store_inst = store;

        auto block = store_inst->get_parent_block().lock();
        if (!block) continue;

        auto ptr = store_inst->addr();
        auto add_inst = std::dynamic_pointer_cast<ir::Add>(store_inst->val());
        if (!add_inst) continue;

        auto op1 = add_inst->get_operands_ref()[0];
        auto op2 = add_inst->get_operands_ref()[1];
        auto inc = (op1 == load_inst) ? op2 : op1;

        // 创建AtomicAdd指令来替换Load-Store-Add序列
        auto atomic_add = ir::AtomicAdd::create(block, ptr, inc);

        // 1. 在store指令之前插入atomic_add指令
        block->add_instruction(store_inst->node, atomic_add);

        // 2. 删除原有的load、store、add指令
        block->erase_instruction(load_inst->node);
        block->erase_instruction(store_inst->node);
        block->erase_instruction(add_inst->node);
    }

    // 将recMap中的减法换成加法
    for (auto &[rec, list] : rec_map) {
        auto old_list = list;
        list.clear();

        for (auto &pair : old_list) {
            auto inst = pair.first;
            auto inc = pair.second;

            if (std::dynamic_pointer_cast<ir::Add>(inst)) {
                list.emplace_back(pair);
                continue;
            }

            auto sub_inst = std::dynamic_pointer_cast<ir::Sub>(inst);
            if (!sub_inst) continue;

            auto block = sub_inst->get_parent_block().lock();
            if (!block) continue;

            // 创建常量0
            auto zero_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
            auto new_sub = ir::Sub::create(block, zero_const, inc);

            // 在sub_inst之前插入new_sub指令
            block->add_instruction(sub_inst->node, new_sub);

            auto op1 = sub_inst->get_operands_ref()[0];
            auto add_inst = ir::Add::create(block, op1, new_sub);

            // 在sub_inst之前插入add_inst指令
            block->add_instruction(sub_inst->node, add_inst);

            // 替换sub_inst的所有使用为add_inst
            util::substitute(sub_inst, add_inst);

            // 删除sub_inst指令
            block->erase_instruction(sub_inst->node);

            list.emplace_back(add_inst, new_sub);
        }
    }

    return true;
}

bool get_rec_phi(std::shared_ptr<ir::Phi> phi,
                 std::shared_ptr<LoopInfo> curLoop,
                 std::shared_ptr<ir::Phi> val,
                 std::shared_ptr<ir::Phi> out) {
    // 对应Java代码中的getRecPhi方法
    if (phi->get_users_ref().size() != 2) return false;

    auto latch = *curLoop->latches.begin();
    auto init = util::get_phi_value(phi, curLoop->pre_header);
    auto rec = util::get_phi_value(phi, latch);

    // 处理rec
    if (auto add_inst = std::dynamic_pointer_cast<ir::Add>(rec)) {
        auto op1 = add_inst->get_operands_ref()[0];
        auto op2 = add_inst->get_operands_ref()[1];

        if (op1 != phi && op2 != phi) return false;

        auto inc = (op1 == phi) ? op2 : op1;
        rec_map[out].emplace_back(add_inst, inc);
    } else if (auto sub_inst = std::dynamic_pointer_cast<ir::Sub>(rec)) {
        auto op1 = sub_inst->get_operands_ref()[0];
        auto op2 = sub_inst->get_operands_ref()[1];

        if (op1 != phi) return false;

        rec_map[out].emplace_back(sub_inst, op2);
    } else if (auto rec_phi = std::dynamic_pointer_cast<ir::Phi>(rec)) {
        // 处理嵌套循环的情况
        // 递归处理嵌套循环的phi节点
        if (!get_rec_phi(rec_phi, curLoop, phi, out)) return false;
    } else {
        return false;
    }

    // 处理init
    if (init == val) {
        // 直接相等，无需处理
    } else if (auto pre_lcssa = std::dynamic_pointer_cast<ir::Phi>(init)) {
        // 处理嵌套循环的init
        // 递归处理嵌套循环的phi节点
        if (!get_rec_phi(pre_lcssa, curLoop, val, out)) return false;
    } else {
        return false;
    }

    return true;
}

std::shared_ptr<ir::Value> get_base_addr(std::shared_ptr<ir::Value> inst) {
    // 对应Java代码中的getBaseAddr方法
    auto ret = inst;
    while (auto gep = std::dynamic_pointer_cast<ir::Getelementptr>(ret)) {
        ret = gep->base_ptr();
    }
    while (auto bitcast = std::dynamic_pointer_cast<ir::Bitcast>(ret)) {
        ret = bitcast->get_operands_ref()[0];
    }
    return ret;
}

}  // namespace opt::pass
