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

struct alignas(64) InserterWrapper {
    ColumnInserter<uint32_t>* int_ins = nullptr;
    ColumnInserter<std::string>* str_ins = nullptr;
};

int thread_count; 

void decode_and_insert_string(const value_t& val, const Plan& plan, InserterWrapper& ins) {
    uint16_t table_id   = val.get_table_id();
    uint16_t column_id  = val.get_column_id();
    uint16_t page_id    = val.get_page_id();
    uint16_t offset_id  = val.get_offset();

    const std::vector<Page*>& pages = plan.inputs[table_id].columns[column_id].pages;

    if (offset_id) { 
        auto* page          = pages[page_id]->data;
        auto num_rows       = *reinterpret_cast<uint16_t*>(page);
        auto  num_non_null  = *reinterpret_cast<uint16_t*>(page + 2);
        auto* offset_begin  = reinterpret_cast<uint16_t*>(page + 4);
        auto* data_begin    = reinterpret_cast<char*>(page + 4 + num_non_null * 2);
        auto* string_begin  = data_begin;
        auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
        char* current_string_ptr = data_begin; 
        uint16_t data_idx = 0;
        
        for (uint16_t k = 0; k < num_rows; ++k) {
            if (get_bitmap(bitmap, k)) {
                auto offset = offset_begin[data_idx++];
                char* string_end = data_begin + offset; 
                
                if (k + 1 == offset_id) {
                    size_t length = string_end - current_string_ptr;
                    ins.str_ins->insert(std::string_view(current_string_ptr, length));
                    return; 
                }
                current_string_ptr = string_end;
            }
        }
    } else { 
        std::string long_str;
        bool first_page = true;
        while (1) {
            auto* page      = pages[page_id]->data;
            auto num_rows   = *reinterpret_cast<uint16_t*>(page);
            if (num_rows == 0xffff || num_rows == 0xfffe) {
                auto    num_chars  = *reinterpret_cast<uint16_t*>(page + 2);
                auto*   data_begin = reinterpret_cast<char*>(page + 4);

                if (first_page) {
                    long_str.assign(data_begin, data_begin + num_chars);
                    first_page = false;
                } else {
                    long_str.insert(long_str.end(), data_begin, data_begin + num_chars);
                }
                ++page_id;
            } else {
                ins.str_ins->insert(long_str);
                break;
            }
        }
    }
}

template<typename ResultType>
struct JoinAlgorithm {
    bool                                             build_left;
    MyColumnarTable&                                 left;
    MyColumnarTable&                                 right;
    ResultType&                                      results;
    const Plan&                                      plan;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;
    std::vector<InserterWrapper>*                    inserters;

    void run() {
        MyColumnarTable& first  = (build_left) ? left : right;
        MyColumnarTable& second = (build_left) ? right : left;
        size_t first_col        = (build_left) ? left_col : right_col;
        size_t second_col       = (build_left) ? right_col : left_col;

        if (first.num_rows == 0 || second.num_rows == 0)
            return;

        UnchainedHashTable::UnchainedHashTableHT hash_table(first, first_col, thread_count);

        ThreadMatch thread_matches[thread_count];
        for (int i = 0; i < thread_count; i++)
            thread_matches[i].v.reserve(100000);

        Column_t& sec_col = second.columns[second_col];

		int page_size = (sec_col.is_idx) ? 1984 : 1024;

        if (sec_col.is_idx) {
            #pragma omp parallel for num_threads(thread_count) schedule(dynamic, page_size)
            for (size_t idx = 0; idx < second.num_rows; idx++) {
                uint32_t key = sec_col.get_val_idx(idx, plan);

                UnchainedHashTable::Tuple *start, *end, *cur;
                int tid = omp_get_thread_num();
                if (hash_table.lookup(key, &start, &end)) {
                    for (cur = start; cur != end; cur++) {
                        if (cur->key != key) 
                            continue;
                        
                        if (build_left) {
                            thread_matches[tid].v.push_back({cur->record, idx});
                        } else {
                            thread_matches[tid].v.push_back({idx, cur->record});
                        }
                    }
                }
            }
        } else {
            #pragma omp parallel for num_threads(thread_count) schedule(dynamic, page_size)
            for (size_t idx = 0; idx < second.num_rows; idx++) {
                const value_t& val = sec_col.get_val_colt(idx);
                if (val.is_none())
                    continue;

                UnchainedHashTable::Tuple *start, *end, *cur;
                int tid = omp_get_thread_num();
                uint32_t key = val.get_int32();
                if (hash_table.lookup(key, &start, &end)) {
                    for (cur = start; cur != end; cur++) {
                        if (cur->key != key) 
                            continue;
                        
                        if (build_left) {
                            thread_matches[tid].v.push_back({cur->record, idx});
                        } else {
                            thread_matches[tid].v.push_back({idx, cur->record});
                        }
                    }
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
            results.num_rows = total_rows;

            #pragma omp parallel for num_threads(thread_count) schedule(static)
            for (size_t col = 0; col < size; col++) {
                auto& ins = (*inserters)[col];
                size_t col_idx = std::get<0>(output_attrs[col]);
                auto type = std::get<1>(output_attrs[col]);

                if (type == DataType::INT32) {
                    for (auto& vec : thread_matches) {
                       for (auto& m : vec.v) {
                            value_t val = (col_idx < left_num_columns) ? 
                                          left.get_val(m.left_index, col_idx) : 
                                          right.get_val(m.right_index, col_idx - left_num_columns);
                            
                            if (val.is_none()) 
                                ins.int_ins->insert_null();
                            else 
                                ins.int_ins->insert(val.get_int32());
                        }
                    }
                    ins.int_ins->finalize();
                } else {
                    for (auto& vec : thread_matches) {
                       for (auto& m : vec.v) {
                            value_t val = (col_idx < left_num_columns) ? 
                                          left.get_val(m.left_index, col_idx) : 
                                          right.get_val(m.right_index, col_idx - left_num_columns);
                            
                            if (val.is_none()) 
                                ins.str_ins->insert_null();
                            else {
                                decode_and_insert_string(val, plan, ins);
                            }
                        }
                    }
                    ins.str_ins->finalize();
                }
            }   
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
            .output_attrs                        = output_attrs,
            .inserters                           = nullptr};
        join_alg.run();
        return results;
    } else {
        ColumnarTable results;  
        results.columns.reserve(output_attrs.size());
        
        std::vector<InserterWrapper> inserters;
        for (size_t i = 0; i < output_attrs.size(); i++) {
            auto type = std::get<1>(output_attrs[i]);
            results.columns.emplace_back(type);
            if (type == DataType::INT32) {
                inserters.push_back({.int_ins = new ColumnInserter<uint32_t>(results.columns[i])});
            } else {
                inserters.push_back({.str_ins = new ColumnInserter<std::string>(results.columns[i])});
            }
        }

        JoinAlgorithm<ColumnarTable> join_alg{.build_left      = build_left,
            .left                                = left,
            .right                               = right,
            .results                             = results,
            .plan                                = plan,
            .left_col                            = join.left_attr,
            .right_col                           = join.right_attr,
            .output_attrs                        = output_attrs,
            .inserters                           = &inserters};

        join_alg.run();

        for (auto& inserter: inserters) {
            delete inserter.int_ins;
            delete inserter.str_ins;
        }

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
                auto* data_begin = reinterpret_cast<uint32_t*>(page + 4); 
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
                    results.columns[column_idx].set_val(row_idx, value_t(table_id, in_col_idx, page_id, 0));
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
    thread_count=16;
    auto ret = execute_impl<ColumnarTable>(plan, plan.root);
    UnchainedHashTable::free_tags();
    return ret; 
}

void* build_context() {
    return nullptr;
}

void destroy_context([[maybe_unused]] void* context) {}

} // namespace Contest
