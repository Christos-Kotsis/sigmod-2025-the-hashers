#include <hardware.h>
#include <plan.h>
#include <table.h>
#include <inner_column.h>
#include <iostream>

#include "attribute.h"
#include "hash_class.h"
#include "myTypes.h"
#include "columnBuilder.h"
#include "statement.h"
#include "unchained_ht.h"
#include <omp.h>
#include <time.h>

namespace Contest {

MyColumnarTable execute_impl(const Plan& plan, size_t node_idx);

int thread_count; 

struct alignas(64) InserterWrapper {
    ColumnInserter<uint32_t>* int_ins = nullptr;
    ColumnInserter<std::string>* str_ins = nullptr;
};

struct alignas(64) thread_root_join_local_data {
    std::vector<InserterWrapper> my_inserters;
    std::vector<Column*>         my_columns;
    size_t my_num_rows;
};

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

struct JoinAlgorithm_root {
    bool                                             build_left;
    MyColumnarTable&                                 left;
    MyColumnarTable&                                 right;
    ColumnarTable&                                   results;
    const Plan&                                      plan;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;

    void run() {
        MyColumnarTable& first  = (build_left) ? left : right;
        MyColumnarTable& second = (build_left) ? right : left;
        size_t first_col        = (build_left) ? left_col : right_col;
        size_t second_col       = (build_left) ? right_col : left_col;

        if (first.num_rows == 0 || second.num_rows == 0)
            return;

        size_t size = output_attrs.size();
        size_t left_num_columns = left.columns.size();
        UnchainedHashTable::UnchainedHashTableHT hash_table(first, first_col, thread_count);

        thread_root_join_local_data threads_data[thread_count];
        for (int tid = 0; tid < thread_count; tid++) {
            for (size_t col = 0; col < size; col++) {
                auto type = std::get<1>(output_attrs[col]);
                Column* new_column = new Column(type);
                if (type == DataType::INT32) 
                    threads_data[tid].my_inserters.push_back({.int_ins = new ColumnInserter<uint32_t>(*new_column)});
                else 
                    threads_data[tid].my_inserters.push_back({.str_ins = new ColumnInserter<std::string>(*new_column)});
                threads_data[tid].my_columns.push_back(new_column);
            }
            threads_data[tid].my_num_rows = 0;
        }

        Column_t& sec_col = second.columns[second_col];
		int page_size = (sec_col.is_idx) ? 1984 : 1024;

        if (sec_col.is_idx) {
            #pragma omp parallel for num_threads(thread_count) schedule(dynamic, page_size)
            for (size_t idx = 0; idx < second.num_rows; idx++) {
                uint32_t key = sec_col.get_val_idx(idx, plan);

                size_t left_idx, right_idx;
                UnchainedHashTable::Tuple *start, *end, *cur;
                int tid = omp_get_thread_num();
                auto& my_thread_data = threads_data[tid];
                if (hash_table.lookup(key, &start, &end)) {
                    for (cur = start; cur != end; cur++) {
                        if (cur->key != key) 
                            continue;
                        
                        if (build_left) {
                            left_idx = cur->record;
                            right_idx = idx;
                        } else {
                            left_idx = idx;
                            right_idx = cur->record;
                        }

                        for (int col = 0; col < size; col++) {
                            auto type = std::get<1>(output_attrs[col]);
                            size_t col_idx = std::get<0>(output_attrs[col]);
                            value_t val = (col_idx < left_num_columns) ? 
                                            left.get_val(left_idx, col_idx) : 
                                            right.get_val(right_idx, col_idx - left_num_columns);
                            if (type == DataType::INT32) {                        
                                my_thread_data.my_inserters[col].int_ins->insert(val.get_int32());
                            } else {
                                decode_and_insert_string(val, plan, my_thread_data.my_inserters[col]);
                            }
                        }
                        my_thread_data.my_num_rows++;
                    }
                }
            }
        } else {
            #pragma omp parallel for num_threads(thread_count) schedule(dynamic, page_size)
            for (size_t idx = 0; idx < second.num_rows; idx++) {
                const value_t& val = sec_col.get_val_colt(idx);
                if (val.is_none())
                    continue;
                uint32_t key = val.get_int32();

                size_t left_idx, right_idx;
                UnchainedHashTable::Tuple *start, *end, *cur;
                int tid = omp_get_thread_num();
                auto& my_thread_data = threads_data[tid];
                if (hash_table.lookup(key, &start, &end)) {
                    for (cur = start; cur != end; cur++) {
                        if (cur->key != key) 
                            continue;
                        
                        if (build_left) {
                            left_idx = cur->record;
                            right_idx = idx;
                        } else {
                            left_idx = idx;
                            right_idx = cur->record;
                        }

                        for (int col = 0; col < size; col++) {
                            auto type = std::get<1>(output_attrs[col]);
                            size_t col_idx = std::get<0>(output_attrs[col]);
                            value_t val = (col_idx < left_num_columns) ? 
                                            left.get_val(left_idx, col_idx) : 
                                            right.get_val(right_idx, col_idx - left_num_columns);
                            if (type == DataType::INT32) {                        
                                my_thread_data.my_inserters[col].int_ins->insert(val.get_int32());
                            } else {
                                decode_and_insert_string(val, plan, my_thread_data.my_inserters[col]);
                            }
                        }
                        my_thread_data.my_num_rows++;
                    }
                }
            }
        }

        size_t total_rows = 0;
        for (int tid = 0; tid < thread_count; tid++) {
            total_rows += threads_data[tid].my_num_rows;
            for (size_t col = 0; col < size; col++) {
                if (threads_data[tid].my_inserters[col].int_ins) 
                    threads_data[tid].my_inserters[col].int_ins->finalize();
                else 
                    threads_data[tid].my_inserters[col].str_ins->finalize();
            }
        }
        results.num_rows = total_rows;

        for (size_t col = 0; col < size; col++) {
            for (int tid = 0; tid < thread_count; tid++) {
                Column* src_col = threads_data[tid].my_columns[col];
                
                results.columns[col].pages.insert(
                    results.columns[col].pages.end(),
                    src_col->pages.begin(),
                    src_col->pages.end()
                );
                src_col->pages.clear(); 
                
                delete threads_data[tid].my_inserters[col].int_ins;
                delete threads_data[tid].my_inserters[col].str_ins;
                delete src_col;
            }
        }
    } 
};

ColumnarTable execute_root_hash_join(const Plan&             plan,
    const JoinNode&                                  join,
    const std::vector<std::tuple<size_t, DataType>>& output_attrs) {

    auto                           left_idx    = join.left;
    auto                           right_idx   = join.right;
    
    auto                           left        = execute_impl(plan, left_idx);
    auto                           right       = execute_impl(plan, right_idx);

    bool build_left = left.num_rows < right.num_rows;
    ColumnarTable results;  
    for (size_t i = 0; i < output_attrs.size(); i++)
        results.columns.emplace_back(std::get<1>(output_attrs[i]));

    JoinAlgorithm_root join_alg{.build_left      = build_left,
        .left                                = left,
        .right                               = right,
        .results                             = results,
        .plan                                = plan,
        .left_col                            = join.left_attr,
        .right_col                           = join.right_attr,
        .output_attrs                        = output_attrs};

    join_alg.run();
    return results;
}

struct alignas(64) thread_ir_join_local_data {
    std::vector<std::vector<MyPage*>> my_data;
    std::vector<int32_t> my_indices;
};

struct JoinAlgorithm_ir {
    bool                                             build_left;
    MyColumnarTable&                                 left;
    MyColumnarTable&                                 right;
    MyColumnarTable&                                 results;
    const Plan&                                      plan;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;

    void run() {
        MyColumnarTable& first  = (build_left) ? left : right;
        MyColumnarTable& second = (build_left) ? right : left;
        size_t first_col        = (build_left) ? left_col : right_col;
        size_t second_col       = (build_left) ? right_col : left_col;

        if (first.num_rows == 0 || second.num_rows == 0)
            return;

        size_t size = output_attrs.size();
        size_t left_num_columns = left.columns.size();
        UnchainedHashTable::UnchainedHashTableHT hash_table(first, first_col, thread_count);

        thread_ir_join_local_data threads_data[thread_count];
        for (int tid = 0; tid < thread_count; tid++) {
            threads_data[tid].my_indices.resize(size, 0);
            threads_data[tid].my_data.resize(size);
            for (int col = 0; col < size; col++)
                threads_data[tid].my_data[col].push_back(new MyPage);
        }

        Column_t& sec_col = second.columns[second_col];
		int page_size = (sec_col.is_idx) ? 1984 : 1024;

        if (sec_col.is_idx) {
            #pragma omp parallel for num_threads(thread_count) schedule(dynamic, page_size)
            for (size_t idx = 0; idx < second.num_rows; idx++) {
                uint32_t key = sec_col.get_val_idx(idx, plan);

                size_t left_idx, right_idx;
                UnchainedHashTable::Tuple *start, *end, *cur;
                int tid = omp_get_thread_num();
                auto& my_thread_data = threads_data[tid];
                if (hash_table.lookup(key, &start, &end)) {
                    for (cur = start; cur != end; cur++) {
                        if (cur->key != key) 
                            continue;
                        
                        if (build_left) {
                            left_idx = cur->record;
                            right_idx = idx;
                        } else {
                            left_idx = idx;
                            right_idx = cur->record;
                        }

                        for (int col = 0; col < size; col++) {
                            size_t col_idx = std::get<0>(output_attrs[col]);
                            value_t val = (col_idx < left_num_columns) ? 
                                            left.get_val(left_idx, col_idx) : 
                                            right.get_val(right_idx, col_idx - left_num_columns);

                            if (my_thread_data.my_indices[col] == 1024) {
                                my_thread_data.my_indices[col] = 0;
                                my_thread_data.my_data[col].push_back(new MyPage);
                            }

                            MyPage* page = my_thread_data.my_data[col].back();
                            value_t* arr = (value_t*)(page->data);
                            arr[my_thread_data.my_indices[col]] = val;
                            my_thread_data.my_indices[col]++;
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
                uint32_t key = val.get_int32();

                size_t left_idx, right_idx;
                UnchainedHashTable::Tuple *start, *end, *cur;
                int tid = omp_get_thread_num();
                auto& my_thread_data = threads_data[tid];
                if (hash_table.lookup(key, &start, &end)) {
                    for (cur = start; cur != end; cur++) {
                        if (cur->key != key) 
                            continue;
                        
                        if (build_left) {
                            left_idx = cur->record;
                            right_idx = idx;
                        } else {
                            left_idx = idx;
                            right_idx = cur->record;
                        }

                        for (int col = 0; col < size; col++) {
                            auto type = std::get<1>(output_attrs[col]);
                            size_t col_idx = std::get<0>(output_attrs[col]);
                            value_t val = (col_idx < left_num_columns) ? 
                                            left.get_val(left_idx, col_idx) : 
                                            right.get_val(right_idx, col_idx - left_num_columns);

                            if (my_thread_data.my_indices[col] == 1024) {
                                my_thread_data.my_indices[col] = 0;
                                my_thread_data.my_data[col].push_back(new MyPage);
                            }

                            MyPage* page = my_thread_data.my_data[col].back();
                            value_t* arr = (value_t*)(page->data);
                            arr[my_thread_data.my_indices[col]] = val;
                            my_thread_data.my_indices[col]++;
                        }
                    }
                }
            }
        }

        size_t total_rows = 0;
        for (int tid = 0; tid < thread_count; tid++) {
            size_t num_of_pages = threads_data[tid].my_data[0].size();
            if (num_of_pages)
                total_rows += (num_of_pages - 1) * 1024 + threads_data[tid].my_indices[0];
        }
        results.num_rows = total_rows;

        for (int col = 0; col < size; col++) {
            for (int tid = 0; tid < thread_count; tid++) {
                if (threads_data[tid].my_data[col].size() > 1) {
                    results.columns[col].pages.insert(
                        results.columns[col].pages.end(),
                        threads_data[tid].my_data[col].begin(), 
                        std::prev(threads_data[tid].my_data[col].end()) 
                    );
                }
            }
        }

        for (int col = 0; col < size; col++) {
            MyPage* last_page = nullptr;
            int last_page_idx = 1024; 

            for (int tid = 0; tid < thread_count; tid++) {
                if (threads_data[tid].my_data[col].size() >= 1) {
                    MyPage* page_to_copy = threads_data[tid].my_data[col].back();
                    int num_of_valt_to_copy = threads_data[tid].my_indices[col];

                    int free_space = 1024 - last_page_idx;

                    if (free_space == 0) {
                        last_page = new MyPage;
                        results.columns[col].pages.push_back(last_page);
                        last_page_idx = 0;
                        free_space = 1024;
                    }

                    value_t* dest = (value_t*)last_page->data;
                    value_t* src = (value_t*)page_to_copy->data;

                    if (free_space >= num_of_valt_to_copy) {
                        memcpy(dest + last_page_idx, src, num_of_valt_to_copy * sizeof(value_t));
                        last_page_idx += num_of_valt_to_copy;
                    } else {
                        memcpy(dest + last_page_idx, src, free_space * sizeof(value_t));
    
                        last_page = new MyPage;
                        results.columns[col].pages.push_back(last_page);
                        int remaining = num_of_valt_to_copy - free_space;
                        
                        memcpy(last_page->data, src + free_space, remaining * sizeof(value_t));
                        last_page_idx = remaining;
                    }

                    delete page_to_copy;
                }
            }
        }
    }
};

MyColumnarTable execute_ir_hash_join(const Plan&             plan,
    const JoinNode&                                  join,
    const std::vector<std::tuple<size_t, DataType>>& output_attrs) {

    auto                           left_idx    = join.left;
    auto                           right_idx   = join.right;
    
    auto                           left        = execute_impl(plan, left_idx);
    auto                           right       = execute_impl(plan, right_idx);

    bool build_left = left.num_rows < right.num_rows;
    MyColumnarTable results = MyColumnarTable(plan, output_attrs.size());
    JoinAlgorithm_ir join_alg{.build_left      = build_left,
        .left                                = left,
        .right                               = right,
        .results                             = results,
        .plan                                = plan,
        .left_col                            = join.left_attr,
        .right_col                           = join.right_attr,
        .output_attrs                        = output_attrs};

    join_alg.run();    
    return results;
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

MyColumnarTable execute_impl(const Plan& plan, size_t node_idx) {
    auto& node = plan.nodes[node_idx];
    return std::visit(
        [&](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, JoinNode>) 
                return execute_ir_hash_join(plan, value, node.output_attrs); 
            else 
                return execute_scan(plan, value, node.output_attrs);
        },
        node.data);
}

ColumnarTable execute(const Plan& plan, [[maybe_unused]] void* context) {
    thread_count=8;
    auto& node = plan.nodes[plan.root];
    const JoinNode& join = std::get<JoinNode>(node.data);
    auto ret = execute_root_hash_join(plan, join, node.output_attrs);
    return ret; 
}

void* build_context() {
    UnchainedHashTable::init_tags();
    return nullptr;
}

void destroy_context([[maybe_unused]] void* context) {
    UnchainedHashTable::free_tags();
}

} // namespace Contest