#include <hardware.h>
#include <plan.h>
#include <table.h>
#include <inner_column.h>

#include <iostream>

#include "robin_hood.h"
#include "cuckoo.h"
#include "hopschotch.h"
#include "hash_class.h"
#include "myTypes.h"
#include "IntermediateColumnBuilder.h"
#include "unchained_ht.h"

namespace Contest {

using ExecuteResult = my_column_store;

ExecuteResult execute_intermediate_impl(const Plan& plan, size_t node_idx);

struct JoinAlgorithm {
    bool                                             build_left;
    ExecuteResult&                                   left;
    ExecuteResult&                                   right;
    ExecuteResult&                                   results;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;

    auto run() {
        // #if (defined(RH) + defined(CK) + defined(HS)) == 0 || (defined(RH) + defined(CK) + defined(HS)) > 1
        //     std::unordered_map<int32_t, std::vector<size_t>> hash_table;
        // #elif defined(RH)
        //     RobinHood::RobinHoodHT<int32_t, std::vector<size_t>, HashClass::TinyHash<int32_t>> hash_table((build_left) ? left.num_rows() : right.num_rows());
        // #elif defined(CK)
        //     Cuckoo::CuckooHT<int32_t, std::vector<size_t>, HashClass::Hasher<int32_t>, HashClass::FastHash<int32_t>> hash_table((build_left) ? left.num_rows() : right.num_rows());
        // #elif defined(HS)
        //     Hopschotch::HopschotchHT<int32_t, std::vector<size_t>, HashClass::Hasher<int32_t>> hash_table((build_left) ? left.num_rows() : right.num_rows());
        // #endif

        ExecuteResult& first = (build_left) ? left : right;
        ExecuteResult& second = (build_left) ? right : left;
        size_t first_col = (build_left) ? left_col : right_col;
        size_t second_col = (build_left) ? right_col : left_col;
        size_t first_rows = build_left ? left.cols[0].size() : right.cols[0].size();
        size_t second_rows = build_left ? right.cols[0].size() : left.cols[0].size();

        UnchainedHashTable::UnchainedHashTableHT hash_table(first, first_col);
        
        IntermediateColumnBuilder builder(output_attrs, left.cols.size(), right.cols.size());

        UnchainedHashTable::Tuple *start, *end, *cur;
        for (size_t idx = 0; idx < second_rows; idx++) {
            value_t val = second.cols[second_col].get(idx);
            if (val.is_int32()) {
                int32_t key = val.get_int32();
                if (hash_table.lookup(key, &start, &end)) {
                    for (cur = start; cur != end; cur++) {
                        if (cur->key != key) 
                            continue;

                        size_t left_idx  = build_left ? cur->record : idx;
                        size_t right_idx = build_left ? idx : cur->record;  
                        builder.append(left, right, left_idx, right_idx);
                    }
                }
            } else if (!val.is_none()) {
                throw std::runtime_error("wrong type of field");
            }
        }
        results = builder.finalize();
    }
};

ExecuteResult execute_hash_join(const Plan&          plan,
    const JoinNode&                                  join,
    const std::vector<std::tuple<size_t, DataType>>& output_attrs) {

    auto                           left_idx    = join.left;
    auto                           right_idx   = join.right;
    
    auto&                          left_node   = plan.nodes[left_idx];
    auto&                          right_node  = plan.nodes[right_idx];
    
    auto&                          left_types  = left_node.output_attrs;
    auto&                          right_types = right_node.output_attrs;
    
    auto                           left        = execute_intermediate_impl(plan, left_idx);
    auto                           right       = execute_intermediate_impl(plan, right_idx);

    ExecuteResult results;

    JoinAlgorithm join_algorithm{.build_left = join.build_left,
        .left                                = left,
        .right                               = right,
        .results                             = results,
        .left_col                            = join.left_attr,
        .right_col                           = join.right_attr,
        .output_attrs                        = output_attrs};

    join_algorithm.run();
    return results;
}

struct RootJoinAlgorithm {
    bool                                             build_left;
    ExecuteResult&                                   left;
    ExecuteResult&                                   right;
    ColumnarTable&                                   results; 
    const Plan&                                            plan;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;
    auto run() {
        // #if (defined(RH) + defined(CK) + defined(HS)) == 0 || (defined(RH) + defined(CK) + defined(HS)) > 1
        //     std::unordered_map<int32_t, std::vector<size_t>> hash_table;
        // #elif defined(RH)
        //     RobinHood::RobinHoodHT<int32_t, std::vector<size_t>, HashClass::TinyHash<int32_t>> hash_table((build_left) ? left.num_rows() : right.num_rows());
        // #elif defined(CK)
        //     Cuckoo::CuckooHT<int32_t, std::vector<size_t>, HashClass::Hasher<int32_t>, HashClass::FastHash<int32_t>> hash_table((build_left) ? left.num_rows() : right.num_rows());
        // #elif defined(HS)
        //     Hopschotch::HopschotchHT<int32_t, std::vector<size_t>, HashClass::Hasher<int32_t>> hash_table((build_left) ? left.num_rows() : right.num_rows());
        // #endif

        ExecuteResult& first = (build_left) ? left : right;
        ExecuteResult& second = (build_left) ? right : left;
        size_t first_col = (build_left) ? left_col : right_col;
        size_t second_col = (build_left) ? right_col : left_col;
        size_t first_rows  = first.cols.empty() ? 0 : first.cols[0].size();
        size_t second_rows = second.cols.empty() ? 0 : second.cols[0].size();

        UnchainedHashTable::UnchainedHashTableHT hash_table(first, first_col);

        size_t left_input_cols = left.cols.size();
        ColumnBuilder colBuilder(output_attrs, plan, left_input_cols);

        UnchainedHashTable::Tuple *start, *end, *cur;
        for (size_t idx = 0; idx < second_rows; idx++) {
            const value_t& val = second.cols[second_col].get(idx);
            if (val.is_int32()) {
                const int32_t key = val.get_int32();
                if (hash_table.lookup(key, &start, &end)) {
                    for (cur = start; cur != end; cur++) {
                        if (cur->key != key)
                            continue;

                        size_t left_idx  = build_left ? cur->record : idx;
                        size_t right_idx = build_left ? idx : cur->record;  
                        colBuilder.append(left, right, left_idx, right_idx);
                    }
                }
            } else if (!val.is_none()) {
                throw std::runtime_error("wrong type of field");
            }
        }
        results = colBuilder.finalize(); 
    }
};

ColumnarTable execute_root_hash_join(const Plan&     plan, 
    const JoinNode&                                  join,
    const std::vector<std::tuple<size_t, DataType>>& output_attrs) {

    auto                           left_idx    = join.left;
    auto                           right_idx   = join.right;
    
    auto&                          left_node   = plan.nodes[left_idx];
    auto&                          right_node  = plan.nodes[right_idx];
    
    auto                           left        = execute_intermediate_impl(plan, left_idx);
    auto                           right       = execute_intermediate_impl(plan, right_idx);

    ColumnarTable results; 

    RootJoinAlgorithm root_join_algorithm{.build_left = join.build_left,
        .left                                = left,
        .right                               = right,
        .results                             = results,
        .plan                                = plan,
        .left_col                            = join.left_attr,
        .right_col                           = join.right_attr,
        .output_attrs                        = output_attrs};

    root_join_algorithm.run();
    return results;
}

ExecuteResult execute_scan(const Plan&               plan,
    const ScanNode&                                  scan,
    const std::vector<std::tuple<size_t, DataType>>& output_attrs) {

    auto                           table_id = scan.base_table_id;
    auto&                          table    = plan.inputs[table_id];

    namespace views = ranges::views;
    my_column_store results(output_attrs.size());

    auto task = [&](size_t begin, size_t end) {
        for (size_t column_idx = begin; column_idx < end; ++column_idx) {
            size_t in_col_idx = std::get<0>(output_attrs[column_idx]); 
            auto& column = table.columns[in_col_idx];

            size_t row_idx = 0;
            uint16_t page_id = 0;

            for (auto* page: column.pages | views::transform([](auto* page) { return page->data; })) {
                switch (column.type) {
                case DataType::INT32: {
                    auto  num_rows   = *reinterpret_cast<uint16_t*>(page); 
                    auto* data_begin = reinterpret_cast<int32_t*>(page + 4); 
                    auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8); 
                    uint16_t data_idx = 0;

                    for (uint16_t i = 0; i < num_rows; ++i) {
                        if (get_bitmap(bitmap, i)) {
                            auto value = data_begin[data_idx++];
                            if (row_idx >= table.num_rows) {
                                throw std::runtime_error("row_idx");
                            }
                            results.cols[column_idx].append(value_t(value));
                            row_idx++;
                        } else {
                            results.cols[column_idx].append(value_t());
                            row_idx++;
                        }
                    }
                    break;
                }
                case DataType::VARCHAR: {
                    auto num_rows = *reinterpret_cast<uint16_t*>(page);
                    if (num_rows == 0xffff) {
                        if (row_idx >= table.num_rows) {
                            throw std::runtime_error("row_idx");
                        }
                        results.cols[column_idx].append(value_t(table_id, in_col_idx, page_id, 0));
                        row_idx++;
                    } else if (!(num_rows == 0xfffe)) {
                        auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
                        for (uint16_t i = 0; i < num_rows; ++i) {
                            if (get_bitmap(bitmap, i)) {
                                if (row_idx >= table.num_rows) {
                                    throw std::runtime_error("row_idx");
                                }
                                results.cols[column_idx].append(value_t(table_id, in_col_idx, page_id, i + 1));
                                row_idx++;
                            } else {
                                results.cols[column_idx].append(value_t());
                                row_idx++;
                            }
                        }
                    }
                    break;
                }
                default: {
                    throw std::runtime_error("unsupported data type in scan");
                }
                }
                page_id++;
            }
        }
    };
    filter_tp.run(task, output_attrs.size());
    return results;
}

ExecuteResult execute_intermediate_impl(const Plan& plan, size_t node_idx) {
    auto& node = plan.nodes[node_idx];
    return std::visit(
        [&](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, JoinNode>) {
                return execute_hash_join(plan, value, node.output_attrs); 
            } else {
                return execute_scan(plan, value, node.output_attrs);
            }
        },
        node.data);
}

ColumnarTable execute_root_impl(const Plan& plan, size_t node_idx) { 
    auto& node = plan.nodes[node_idx];
    try {
        const JoinNode& join = std::get<JoinNode>(node.data);
        return execute_root_hash_join(plan, join, node.output_attrs); 
    } catch (const std::bad_variant_access&) {
        throw std::runtime_error("Expected JoinNode, but variant holds a different type");
    }
}

ColumnarTable execute(const Plan& plan, [[maybe_unused]] void* context) {
    namespace views = ranges::views;
    UnchainedHashTable::init_tags();
    auto ret        = execute_root_impl(plan, plan.root);

    return ret; 
}

void* build_context() {
    return nullptr;
}

void destroy_context([[maybe_unused]] void* context) {}

} // namespace Contest