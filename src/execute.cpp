#include <hardware.h>
#include <plan.h>
#include <table.h>
#include <inner_column.h>

#include "hash_class.h"
#include "myTypes.h"
#include "IntermediateColumnBuilder.h"
#include "unchained_ht.h"

namespace Contest {

MyColumnarTable execute_intermediate_impl(const Plan& plan, size_t node_idx);

struct JoinAlgorithm {
    bool                                             build_left;
    MyColumnarTable&                                 left;
    MyColumnarTable&                                 right;
    MyColumnarTable&                                 results;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;

    auto run() {
        MyColumnarTable& first = (build_left) ? left : right;
        MyColumnarTable& second = (build_left) ? right : left;
        size_t first_col = (build_left) ? left_col : right_col;
        size_t second_col = (build_left) ? right_col : left_col;
        auto& my_left = (build_left) ? first : second;
        auto& my_right = (build_left) ? second : first;

        UnchainedHashTable::UnchainedHashTableHT hash_table(first, first_col);
        UnchainedHashTable::Tuple *start, *end, *cur;

        size_t left_idx, right_idx, col, result_row = 0;
        for (size_t idx = 0; idx < second.num_rows; idx++) {
            value_t val = second.get_at(idx, second_col);
            if (val.is_int32()) {
                int32_t key = val.get_int32();
                if (hash_table.lookup(key, &start, &end)) {
                    for (cur = start; cur != end; cur++) {
                        if (cur->key != key) 
                            continue;

                        left_idx  = build_left ? cur->record : idx;
                        right_idx = build_left ? idx : cur->record;  
                        col = 0;
                        for (auto [col_idx, _]: output_attrs) {
                            if (col_idx < my_left.columns.size())
                                results.set_at(result_row, col, my_left.get_at(left_idx, col_idx));
                            else
                                results.set_at(result_row, col, my_right.get_at(right_idx, col_idx - my_left.columns.size()));
                            col++;
                        }
                        result_row++;
                    }
                }
            } else if (!val.is_none()) {
                throw std::runtime_error("wrong type of field");
            }
        }
    }
};

MyColumnarTable execute_hash_join(const Plan&          plan,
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

    MyColumnarTable results = MyColumnarTable(output_attrs.size());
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
    MyColumnarTable&                                 left;
    MyColumnarTable&                                 right;
    ColumnarTable&                                   results; 
    const Plan&                                      plan;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;

    auto run() {
        MyColumnarTable& first = (build_left) ? left : right;
        MyColumnarTable& second = (build_left) ? right : left;
        size_t first_col = (build_left) ? left_col : right_col;
        size_t second_col = (build_left) ? right_col : left_col;

        ColumnBuilder colBuilder(output_attrs, plan);
        
        UnchainedHashTable::UnchainedHashTableHT hash_table(first, first_col);
        UnchainedHashTable::Tuple *start, *end, *cur;

        size_t left_idx, right_idx;
        for (size_t idx = 0; idx < second.num_rows; idx++) {
            const value_t& val = second.get_at(idx, second_col);
            if (val.is_int32()) {
                const int32_t key = val.get_int32();                
                if (hash_table.lookup(key, &start, &end)) {
                    for (cur = start; cur != end; cur++) {
                        if (cur->key != key)
                            continue;

                        left_idx  = build_left ? cur->record : idx;
                        right_idx = build_left ? idx : cur->record;  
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

MyColumnarTable execute_scan(const Plan&               plan,
    const ScanNode&                                  scan,
    const std::vector<std::tuple<size_t, DataType>>& output_attrs) {

    auto                           table_id = scan.base_table_id;
    auto&                          table    = plan.inputs[table_id];

    namespace views = ranges::views;
    MyColumnarTable results(table.num_rows, output_attrs.size());
    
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
                            results.set_at(row_idx, column_idx, value_t(value));
                        } else {
                            results.set_at(row_idx, column_idx, value_t());
                        }
                        row_idx++;
                    }
                    break;
                }
                case DataType::VARCHAR: {
                    auto num_rows = *reinterpret_cast<uint16_t*>(page);
                    if (num_rows == 0xffff) {
                        if (row_idx >= table.num_rows) {
                            throw std::runtime_error("row_idx");
                        }
                        results.set_at(row_idx, column_idx, value_t(table_id, in_col_idx, page_id, 0));
                        row_idx++;
                    } else if (!(num_rows == 0xfffe)) {
                        auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
                        for (uint16_t i = 0; i < num_rows; ++i) {
                            if (get_bitmap(bitmap, i)) {
                                if (row_idx >= table.num_rows) {
                                    throw std::runtime_error("row_idx");
                                }
                                results.set_at(row_idx, column_idx, value_t(table_id, in_col_idx, page_id, i + 1));
                            } else {
                                results.set_at(row_idx, column_idx, value_t());
                            }
                            row_idx++;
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

MyColumnarTable execute_intermediate_impl(const Plan& plan, size_t node_idx) {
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
    UnchainedHashTable::init_tags();
    auto ret        = execute_root_impl(plan, plan.root);
    return ret; 
}

void* build_context() {
    return nullptr;
}

void destroy_context([[maybe_unused]] void* context) {}

} // namespace Contest