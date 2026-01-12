#include <hardware.h>
#include <plan.h>
#include <table.h>
#include <inner_column.h>
#include <iostream>

#include "hash_class.h"
#include "myTypes.h"
#include "columnBuilder.h"
#include "unchained_ht.h"
#include <omp.h>
#include <time.h>

namespace Contest {

template<typename ResultType>
ResultType execute_impl(const Plan& plan, size_t node_idx);

struct match {
    size_t left_index;
    size_t right_index;
};

struct alignas(64) ThreadMatch {
    std::vector<match> v;
};

int thread_count; 

template<typename ResultType>
struct JoinAlgorithm {
    bool                                             build_left;
    MyColumnarTable&                                 left;
    MyColumnarTable&                                 right;
    ResultType&                                      results;
    const Plan&                                      plan;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;
    ColumnBuilder*                                   builder;   

    void run() {
        MyColumnarTable& first  = (build_left) ? left : right;
        MyColumnarTable& second = (build_left) ? right : left;
        size_t first_col        = (build_left) ? left_col : right_col;
        size_t second_col       = (build_left) ? right_col : left_col;

        if (first.num_rows == 0 || second.num_rows == 0) {
            if constexpr(std::is_same_v<ResultType, ColumnarTable>)
                results = builder->finalize();
            return;
        }

        // int thread_count = std::thread::hardware_concurrency();
        UnchainedHashTable::UnchainedHashTableHT hash_table(first, first_col);

        ThreadMatch thread_matches[thread_count];
        for (int i = 0; i < thread_count; i++)
            thread_matches[i].v.reserve(200);

        #pragma omp parallel for num_threads(thread_count) schedule(static)
        for (size_t idx = 0; idx < second.num_rows; idx++) {
            const value_t& val = second.get_val(idx, second_col);
            if (val.is_none())
                continue;

            size_t left_idx, right_idx;
            UnchainedHashTable::Tuple *start, *end, *cur;
            int tid = omp_get_thread_num();
            const int32_t key = val.get_int32();
            if (hash_table.lookup(key, &start, &end)) {
                for (cur = start; cur != end; cur++) {
                    if (cur->key != key) 
                        continue;
					
                    if (build_left) {
                        left_idx  = cur->record;
                        right_idx = idx;
                    } else {
                        left_idx  = idx;
                        right_idx = cur->record;
                    }

                    thread_matches[tid].v.push_back({left_idx, right_idx});
                }
            }
        }

        size_t total_rows = 0;
        for (auto& vec: thread_matches)
            total_rows += vec.v.size();

        size_t left_num_columns = left.columns.size();
        size_t size = output_attrs.size();

        if constexpr (std::is_same_v<ResultType, MyColumnarTable>) { 

            results.num_rows = total_rows;
            for (int i = 0; i < size; i++)
          		results.columns[i].reserve_pages(total_rows);
            
            #pragma omp parallel for num_threads(thread_count) schedule(static)
            for (size_t col = 0; col < size; col++) {
                size_t col_idx = std::get<0>(output_attrs[col]);
                size_t result_row = 0;
                for (auto& vec : thread_matches) {
                    for (auto& m : vec.v) {
                        if (col_idx < left_num_columns)
                            results.columns[col].set_val(result_row, left.get_val(m.left_index, col_idx));
                        else
                            results.columns[col].set_val(result_row, right.get_val(m.right_index, col_idx - left_num_columns));
                        result_row++;
                    }
                }
            }
        } else {
            builder->total_rows = total_rows;

            // struct timespec start, end;
            // clock_gettime(CLOCK_MONOTONIC, &start);
            
            #pragma omp parallel for num_threads(thread_count) schedule(static)
            for (size_t col = 0; col < size; col++) {
                size_t col_idx = std::get<0>(output_attrs[col]);
                for (auto& vec : thread_matches) {
                    for (auto& m : vec.v) {
                        if (col_idx < left_num_columns)
                            builder->append(col, left.get_val(m.left_index, col_idx));
                        else
                            builder->append(col, right.get_val(m.right_index, col_idx - left_num_columns));
                    }
                }
            }   
            results = builder->finalize();
            // clock_gettime(CLOCK_MONOTONIC, &end);

            // double elapsed_ms = (end.tv_sec - start.tv_sec) * 1000.0 + 
            //                     (end.tv_nsec - start.tv_nsec) / 1000000.0;

            // std::cout << "Χρόνος εκτέλεσης: " << elapsed_ms << " ms" << std::endl;
        }
    }
};

template<typename ResultType>
ResultType execute_hash_join(const Plan&             plan,
    const JoinNode&                                  join,
    const std::vector<std::tuple<size_t, DataType>>& output_attrs) {

    auto                           left_idx    = join.left;
    auto                           right_idx   = join.right;
    
    auto                           left        = execute_impl<MyColumnarTable>(plan, left_idx);
    auto                           right       = execute_impl<MyColumnarTable>(plan, right_idx);

    bool build_left = left.num_rows < right.num_rows;
    if constexpr (std::is_same_v<ResultType, MyColumnarTable>) {
        MyColumnarTable results = MyColumnarTable(plan, output_attrs.size());
        JoinAlgorithm<MyColumnarTable> join_alg{.build_left      = build_left,
            .left                                = left,
            .right                               = right,
            .results                             = results,
            .plan                                = plan,
            .left_col                            = join.left_attr,
            .right_col                           = join.right_attr,
            .output_attrs                        = output_attrs};
        join_alg.builder = nullptr;
        join_alg.run();
        return results;
    } else {
        ColumnarTable results;
        JoinAlgorithm<ColumnarTable> join_alg{.build_left      = build_left,
            .left                                = left,
            .right                               = right,
            .results                             = results,
            .plan                                = plan,
            .left_col                            = join.left_attr,
            .right_col                           = join.right_attr,
            .output_attrs                        = output_attrs};
        ColumnBuilder builder(output_attrs, plan);
        join_alg.builder = &builder;
        join_alg.run();
        return results;
    }
}

MyColumnarTable execute_scan(const Plan&             plan,
    const ScanNode&                                  scan,
    const std::vector<std::tuple<size_t, DataType>>& output_attrs) {

    auto                           table_id = scan.base_table_id;
    auto&                          table    = plan.inputs[table_id];

    namespace views = ranges::views;
    MyColumnarTable results(plan, output_attrs.size());

    value_t null_value_t = value_t();
    results.num_rows = table.num_rows;

    #pragma omp parallel for schedule(static) num_threads(thread_count)
    for (size_t column_idx = 0; column_idx < output_attrs.size(); ++column_idx) {
        size_t in_col_idx = std::get<0>(output_attrs[column_idx]); 
        auto& column = table.columns[in_col_idx];

        bool is_idx = true;
        size_t sum_rows = 0;
        if (column.type == DataType::INT32) { 
            for (auto* page: column.pages | views::transform([](auto* page) { return page->data; })) {
                auto  num_rows   = *reinterpret_cast<uint16_t*>(page);
                auto  num_non_null   = *reinterpret_cast<uint16_t*>(page + sizeof(uint16_t)); 
                sum_rows += num_rows;
                if (num_rows != num_non_null) { 
                    is_idx = false;
                    break;
                }
            }
            if (is_idx) {
                results.set_idx(column_idx, table_id, in_col_idx);
                continue;
            }
        } else {
            is_idx = false;
        }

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
                        results.columns[column_idx].set_val(row_idx, value_t(value));
                    } else {
                        results.columns[column_idx].set_val(row_idx, null_value_t);
                    }
                    row_idx++;
                }
                break;
            }
            case DataType::VARCHAR: {
                auto num_rows = *reinterpret_cast<uint16_t*>(page);
                if (num_rows == 0xffff) {
                    results.set_val(row_idx, column_idx, value_t(table_id, in_col_idx, page_id, 0));
                    row_idx++;
                } else if (!(num_rows == 0xfffe)) {
                    auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
                    for (uint16_t i = 0; i < num_rows; ++i) {
                        if (get_bitmap(bitmap, i)) {
                            results.columns[column_idx].set_val(row_idx, value_t(table_id, in_col_idx, page_id, i + 1));
                        } else {
                            results.columns[column_idx].set_val(row_idx, null_value_t);
                        }
                        row_idx++;
                    }
                }
                break;
            }
            }
            page_id++;
        }
    }
    return results;
}

template<typename ResultType>
ResultType execute_impl(const Plan& plan, size_t node_idx) {
    auto& node = plan.nodes[node_idx];
    
    if constexpr (std::is_same_v<ResultType, ColumnarTable>) {
        const JoinNode& join = std::get<JoinNode>(node.data);
        return execute_hash_join<ColumnarTable>(plan, join, node.output_attrs);
    } else {    // MyColumnarTable
        return std::visit(
            [&](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, JoinNode>) 
                    return execute_hash_join<MyColumnarTable>(plan, value, node.output_attrs); 
                else 
                    return execute_scan(plan, value, node.output_attrs);
            },
            node.data);
    }
}

ColumnarTable execute(const Plan& plan, [[maybe_unused]] void* context) {
    UnchainedHashTable::init_tags();
    thread_count=std::thread::hardware_concurrency();
    auto ret = execute_impl<ColumnarTable>(plan, plan.root);
    UnchainedHashTable::free_tags();
    return ret; 
}

void* build_context() {
    return nullptr;
}

void destroy_context([[maybe_unused]] void* context) {}

} // namespace Contest
