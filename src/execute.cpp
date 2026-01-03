#include <hardware.h>
#include <plan.h>
#include <table.h>
#include <inner_column.h>
#include <atomic>

#include "hash_class.h"
#include "myTypes.h"
#include "columnBuilder.h"
#include "unchained_ht.h"

namespace Contest {

template<typename ResultType>
ResultType execute_impl(const Plan& plan, size_t node_idx);

struct thread_work {
    std::atomic<int> current_page; 
    size_t end_page;
};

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

    struct Match {
        size_t left_idx;
        size_t right_idx;
    };

    void run() {
        MyColumnarTable& first  = build_left ? left  : right;
        MyColumnarTable& second = build_left ? right : left;
        size_t first_col        = build_left ? left_col  : right_col;
        size_t second_col       = build_left ? right_col : left_col;

        size_t left_num_columns = left.columns.size();

        if (first.num_rows == 0 || second.num_rows == 0) {
            if constexpr(std::is_same_v<ResultType, ColumnarTable>)
                results = builder->finalize();
            return;
        }

        UnchainedHashTable::UnchainedHashTableHT hash_table(first, first_col);

        size_t num_threads = std::thread::hardware_concurrency();
        thread_work tw[num_threads];

        size_t total_rows = second.num_rows;
        size_t total_pages = second.columns[second_col].total_pages(plan);
        
        size_t rows_per_page = (second.columns[second_col].is_idx) ? 1984 : PAGE_SIZE / sizeof(value_t);
        size_t pages_per_thread = total_pages / num_threads + 1;

        std::vector<std::vector<Match>> thread_matches(num_threads);
        std::vector<std::thread> threads;

        for (size_t t = 0; t < num_threads; t++) {
            tw[t].current_page =  t * pages_per_thread;
            tw[t].end_page = std::min(tw[t].current_page + pages_per_thread, total_pages);
        }

        for (size_t t = 0; t < num_threads; t++) {
            threads.emplace_back([&, t]() {
                UnchainedHashTable::Tuple *range_start, *range_end, *cur;
                size_t page_idx;
                bool work_stealing_phase = false;

                while (1) {
                    if (!work_stealing_phase) {
                        page_idx = tw[t].current_page.fetch_add(1);
                        if (page_idx >= tw[t].end_page) {
                            work_stealing_phase = true;
                        }
                    }
                    
                    if (work_stealing_phase) { // work-stealing phase
                        int i;
                        for (i = 0; i < num_threads; i++) {
                            page_idx = tw[i].current_page.fetch_add(1);
                            if (page_idx < tw[i].end_page)
                                break;
                        }
                        if (i == num_threads)
                            break;
                    }
                    
                    size_t my_start = page_idx * rows_per_page;
                    size_t my_end = std::min(my_start + rows_per_page, total_rows);

                    for (size_t idx = my_start; idx < my_end; idx++) {
                        const value_t& val = second.get_val(idx, second_col);
                        if (!val.is_int32())
                            continue;

                        int32_t key = val.get_int32();

                        if (hash_table.lookup(key, &range_start, &range_end)) {
                            for (cur = range_start; cur != range_end; ++cur) {
                                if (cur->key != key)
                                    continue;

                                size_t left_idx  = build_left ? cur->record - 1 : idx;
                                size_t right_idx = build_left ? idx : cur->record - 1;

                                thread_matches[t].push_back({left_idx, right_idx});
                            }
                        }
                    }
                }
            });
        }

        for (auto& th : threads)
            th.join();

        if constexpr (std::is_same_v<ResultType, MyColumnarTable>) {
            size_t result_row = 0;
            for (auto& vec : thread_matches) {
                for (auto& m : vec) {
                    size_t col = 0;
                    for (auto [col_idx, _] : output_attrs) {
                        if (col_idx < left_num_columns)
                            results.set_val(result_row, col, left.get_val(m.left_idx, col_idx));
                        else
                            results.set_val(result_row, col, right.get_val(m.right_idx, col_idx - left_num_columns));
                        col++;
                    }
                    result_row++;
                }
            }

        } else {
            for (auto& vec : thread_matches)
                for (auto& m : vec) 
                    builder->append(left, right, m.left_idx, m.right_idx);
            results = builder->finalize();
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
    
    auto task = [&](size_t begin, size_t end) {
        for (size_t column_idx = begin; column_idx < end; ++column_idx) {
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
            } else {
                is_idx = false;
            }

            if (is_idx) {
                results.num_rows = sum_rows;
                results.set_idx(column_idx, table_id, in_col_idx);
                continue;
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
                            if (row_idx >= table.num_rows) {
                                throw std::runtime_error("row_idx");
                            }
                            results.set_val(row_idx, column_idx, value_t(value));
                        } else {
                            results.set_val(row_idx, column_idx, value_t());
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
                        results.set_val(row_idx, column_idx, value_t(table_id, in_col_idx, page_id, 0));
                        row_idx++;
                    } else if (!(num_rows == 0xfffe)) {
                        auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
                        for (uint16_t i = 0; i < num_rows; ++i) {
                            if (get_bitmap(bitmap, i)) {
                                if (row_idx >= table.num_rows) {
                                    throw std::runtime_error("row_idx");
                                }
                                results.set_val(row_idx, column_idx, value_t(table_id, in_col_idx, page_id, i + 1));
                            } else {
                                results.set_val(row_idx, column_idx, value_t());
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
    auto ret = execute_impl<ColumnarTable>(plan, plan.root);
    UnchainedHashTable::free_tags();

    return ret; 
}

void* build_context() {
    return nullptr;
}

void destroy_context([[maybe_unused]] void* context) {}

} // namespace Contest
