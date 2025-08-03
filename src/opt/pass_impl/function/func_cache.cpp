#include "ir/instruction.hpp"
#include "ir/support.hpp"
#include "ir/type.hpp"
#include "ir/value.hpp"
#include "opt/pass.hpp"

namespace opt::pass {

// 静态成员变量
static std::shared_ptr<ir::Function> lookup_func = nullptr;
static const int table_size = 1021;

// 获取查找库函数
static std::shared_ptr<ir::Function> get_lookup_lib_func() {
    if (lookup_func != nullptr) return lookup_func;

    // 创建查找表数组类型
    auto table_array_type = ir::ArrayType::get(ir::IntegerType::get(32), table_size * 4);

    // 创建函数类型：i32* (i32*, i32, i32)
    std::vector<std::shared_ptr<ir::Type>> param_types;
    param_types.push_back(ir::PointerType::get(table_array_type));  // 查找表指针
    param_types.push_back(ir::IntegerType::get(32));                // 第一个参数
    param_types.push_back(ir::IntegerType::get(32));                // 第二个参数

    auto func_type = ir::FunctionType::get(ir::IntegerType::get(32), param_types);

    lookup_func = std::make_shared<ir::Function>(func_type, "GCCCacheLookup");
    return lookup_func;
}

// 在函数上运行缓存优化
static void run_on_func(std::shared_ptr<ir::Function> function, ir::Module *module) {
    auto lookup_lib_func = get_lookup_lib_func();

    auto table_array_type = ir::ArrayType::get(ir::IntegerType::get(32), table_size * 4);
    auto table_type = ir::PointerType::get(table_array_type);
    auto lut_init = ir::get_zero(table_array_type);
    auto lut = std::make_shared<ir::GlobalVariable>(table_type, lut_init, false, "lut_" + function->get_name());

    module->get_global_variables_ref().push_back(lut);

    std::vector<std::shared_ptr<ir::Value>> lut_args;

    lut_args.push_back(lut);

    auto old_entry = function->get_basic_blocks_ref().front();

    auto new_entry = std::make_shared<ir::BasicBlock>(function, function->get_name() + "_LUT");

    function->add_basic_blocks({new_entry});
    auto &blocks = function->get_basic_blocks_ref();
    auto it = std::find(blocks.begin(), blocks.end(), old_entry);
    blocks.insert(it, new_entry);

    for (auto &arg : function->get_arguments_ref()) {
        if (arg->get_type()->is_integer_ty() && arg->get_type()->bits_num() == 32) {
            lut_args.push_back(arg);
        } else {
            auto bitcast = ir::Bitcast::create(new_entry, arg, ir::IntegerType::get(32), gen_local_var_name());
            new_entry->add_instruction(new_entry->get_instructions_ref().end(), bitcast);
            lut_args.push_back(bitcast);
        }
    }

    while (lut_args.size() < 3) {
        auto zero_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
        lut_args.push_back(zero_const);
    }

    auto call = ir::Call::create(new_entry, lookup_lib_func, lut_args, gen_local_var_name());
    new_entry->add_instruction(new_entry->get_instructions_ref().end(), call);

    std::vector<std::shared_ptr<ir::Value>> offsets;

    auto offset_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 2);
    offsets.push_back(offset_const);

    auto val_ptr = ir::Getelementptr::create(new_entry, call, offsets, gen_local_var_name());
    new_entry->add_instruction(new_entry->get_instructions_ref().end(), val_ptr);

    auto val_ptr_type = std::dynamic_pointer_cast<ir::PointerType>(val_ptr->get_type());
    if (val_ptr_type && val_ptr_type->get_reference_type() != function->get_return_type()) {
        auto target_ptr_type = ir::PointerType::get(function->get_return_type());
        auto new_val_ptr = ir::Bitcast::create(new_entry, val_ptr, target_ptr_type, gen_local_var_name());
        new_entry->add_instruction(new_entry->get_instructions_ref().end(), new_val_ptr);
        val_ptr = std::dynamic_pointer_cast<ir::Getelementptr>(new_val_ptr);
    }

    offsets.clear();

    auto offset_const2 = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 3);
    offsets.push_back(offset_const2);

    auto has_val_ptr = ir::Getelementptr::create(new_entry, call, offsets, gen_local_var_name());
    new_entry->add_instruction(new_entry->get_instructions_ref().end(), has_val_ptr);

    auto load_has_val = ir::Load::create(new_entry, has_val_ptr, gen_local_var_name());
    new_entry->add_instruction(new_entry->get_instructions_ref().end(), load_has_val);

    auto zero_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 0);
    auto has_val_cond =
        ir::ICmp::create(new_entry, ir::ICmp::ICmpType::NE, load_has_val, zero_const, gen_local_var_name());
    new_entry->add_instruction(new_entry->get_instructions_ref().end(), has_val_cond);

    auto lut_exit = std::make_shared<ir::BasicBlock>(function, function->get_name() + "_LUT_EXIT");
    function->add_basic_blocks({lut_exit});

    auto br = ir::Br::create(new_entry, has_val_cond, lut_exit, old_entry, gen_local_var_name());
    new_entry->add_instruction(new_entry->get_instructions_ref().end(), br);

    // br.setProbability(0.9);
    // 注意：C++架构中没有概率设置功能，跳过

    auto ret_val = ir::Load::create(lut_exit, val_ptr, gen_local_var_name());
    lut_exit->add_instruction(lut_exit->get_instructions_ref().end(), ret_val);

    auto ret_inst = ir::Ret::create(lut_exit, ret_val, gen_local_var_name());
    lut_exit->add_instruction(lut_exit->get_instructions_ref().end(), ret_inst);

    // 在所有返回指令前插入存储操作
    for (auto &block : function->get_basic_blocks_ref()) {
        if (block == lut_exit) continue;

        auto terminator = block->tail_instruction();
        if (auto ret = std::dynamic_pointer_cast<ir::Ret>(terminator)) {
            auto ret_value = ret->get_operands_ref()[0];

            // 存储hasVal = 1
            auto one_const = std::make_shared<ir::ConstantInt>(ir::IntegerType::get(32), 1);
            auto store1 = ir::Store::create(block, one_const, has_val_ptr, gen_local_var_name());
            block->add_instruction(block->get_instructions_ref().end(), store1);

            // 存储返回值
            auto store2 = ir::Store::create(block, ret_value, val_ptr, gen_local_var_name());
            block->add_instruction(block->get_instructions_ref().end(), store2);
        }
    }
}

bool FuncCache::run(ir::Module *module) {
    // 遍历所有函数
    for (auto &function : module->get_functions()) {
        // 跳过外部函数
        if (function->is_external()) continue;

        // 跳过已经缓存的函数
        if (function->opt_info.is_cached) continue;

        // 获取函数信息
        auto func_info = function->opt_info;

        // 跳过有内存分配、副作用或内存写入的函数
        if (func_info.has_memory_alloc || func_info.has_side_effect || func_info.has_memory_write) {
            continue;
        }

        // 跳过返回void的函数
        if (function->get_return_type()->is_void_ty()) continue;

        // 跳过没有参数的函数
        if (function->get_arguments_ref().empty()) continue;

        // 跳过参数超过2个的函数
        if (function->get_arguments_ref().size() > 2) continue;

        // 计算递归调用次数
        int recursive_call_cnt = 0;
        for (auto &block : function->get_basic_blocks_ref()) {
            for (auto &inst : block->get_instructions_ref()) {
                if (auto call = std::dynamic_pointer_cast<ir::Call>(inst)) {
                    if (call->get_function() == function) {
                        recursive_call_cnt++;
                    }
                }
            }
        }

        // 跳过递归调用少于2次的函数
        if (recursive_call_cnt < 2) continue;

        // 在函数上运行缓存优化
        run_on_func(function, module);
    }

    // 如果创建了查找函数，添加到模块中
    if (lookup_func != nullptr) {
        module->add_function(lookup_func);
    }
    return false;
}

}  // namespace opt::pass
