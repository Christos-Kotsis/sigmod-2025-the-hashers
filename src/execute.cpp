#include <hardware.h>
#include <plan.h>
#include <table.h>
#include <inner_column.h>

#include "robin_hood.h"
#include "cuckoo.h"
#include "hopschotch.h"
#include "hash_class.h"
#include "my_types.h"

namespace Contest {

using ExecuteResult = std::vector<std::vector<value_t>>;
ExecuteResult execute_intermediate_impl(const Plan& plan, size_t node_idx);

bool get_bitmap(const uint8_t* bitmap, uint16_t idx) {
    auto byte_idx = idx / 8;
    auto bit      = idx % 8;
    return bitmap[byte_idx] & (1u << bit);
}

void set_bitmap(std::vector<uint8_t>& bitmap, uint16_t idx) {
    while (bitmap.size() < idx / 8 + 1) {
        bitmap.emplace_back(0);
    }
    auto byte_idx     = idx / 8;
    auto bit          = idx % 8;
    bitmap[byte_idx] |= (1u << bit);
}

void unset_bitmap(std::vector<uint8_t>& bitmap, uint16_t idx) {
    while (bitmap.size() < idx / 8 + 1) {
        bitmap.emplace_back(0);
    }
    auto byte_idx     = idx / 8;
    auto bit          = idx % 8;
    bitmap[byte_idx] &= ~(1u << bit);
}

struct JoinAlgorithm {
    bool                                             build_left;
    ExecuteResult&                                   left;
    ExecuteResult&                                   right;
    ExecuteResult&                                   results;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;

    auto run() {
        #if (defined(RH) + defined(CK) + defined(HS)) == 0 || (defined(RH) + defined(CK) + defined(HS)) > 1
            std::unordered_map<int32_t, std::vector<size_t>> hash_table;
        #elif defined(RH)
            RobinHood::RobinHoodHT<int32_t, std::vector<size_t>, HashClass::TinyHash<int32_t>> hash_table((build_left) ? left.size() : right.size());
        #elif defined(CK)
            Cuckoo::CuckooHT<int32_t, std::vector<size_t>, HashClass::Hasher<int32_t>, HashClass::FastHash<int32_t>> hash_table((build_left) ? left.size() : right.size());
        #elif defined(HS)
            Hopschotch::HopschotchHT<int32_t, std::vector<size_t>, HashClass::Hasher<int32_t>> hash_table((build_left) ? left.size() : right.size());
        #endif

        ExecuteResult& first = (build_left) ? left : right;
        size_t first_col = (build_left) ? left_col : right_col;
        ExecuteResult& second = (build_left) ? right : left;
        size_t second_col = (build_left) ? right_col : left_col;
        namespace views = ranges::views;

        for (auto&& [idx, record]: first | views::enumerate) {
            value_t val = record[first_col];    
            if (val.is_int32()) {
                int32_t key = val.get_int32();
                if (auto itr = hash_table.find(key); itr == hash_table.end()) {
                    hash_table.emplace(key, std::vector<size_t>(1, idx));
                } else {
                    itr->second.push_back(idx);
                }
            } else if (!val.is_none()) {
                throw std::runtime_error("wrong type of field");
            }
        }
        for (auto& second_record: second) {
            value_t val = second_record[second_col]; 
            if (val.is_int32()) {
                int32_t key = val.get_int32();
                if (auto itr = hash_table.find(key); itr != hash_table.end()) { 
                    for (auto first_idx: itr->second) {

                        auto& left_record = (build_left) ? first[first_idx] : second_record;
                        auto& right_record = (build_left) ? second_record : first[first_idx];

                        std::vector<value_t> new_record;
                        new_record.reserve(output_attrs.size());
                        for (auto [col_idx, _]: output_attrs) {
                            if (col_idx < left_record.size()) {
                                new_record.emplace_back(left_record[col_idx]);
                            } else {
                                new_record.emplace_back(
                                    right_record[col_idx - left_record.size()]);
                            }
                        }
                        
                        results.emplace_back(std::move(new_record));
                    }
                }
            } else if (!val.is_none()) {
                throw std::runtime_error("wrong type of field");
            }
        }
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

/* Buffers INT32 values from value_t into pages 
 * and saves them into the given column */
struct ColumnINT32 {
    Column&                 column;
    uint16_t                num_rows = 0;
    std::vector<int32_t>    data;
    std::vector<uint8_t>    bitmap;

    ColumnINT32(Column& col) : column(col) {
        data.reserve(2048);
        bitmap.reserve(256);
    }

    void save_page() {
        auto* page                             = column.new_page()->data;
        *reinterpret_cast<uint16_t*>(page)     = num_rows;
        *reinterpret_cast<uint16_t*>(page + 2) = static_cast<uint16_t>(data.size());
        memcpy(page + 4, data.data(), data.size() * 4);
        memcpy(page + PAGE_SIZE - bitmap.size(), bitmap.data(), bitmap.size());
        
        num_rows = 0;
        data.clear();
        bitmap.clear();
    }

    void append(const value_t& value) {
        size_t next_data_size  = data.size() + (value.is_int32() ? 1 : 0);
        size_t next_num_rows   = num_rows + 1;
        size_t bitmap_bytes    = next_num_rows / 8 + 1;
        size_t needed_bytes    = 4 + next_data_size * sizeof(int32_t) + bitmap_bytes;

        if (needed_bytes > PAGE_SIZE) {
            save_page();
            next_data_size  = (value.is_int32() ? 1 : 0);
            next_num_rows   = 1;
            bitmap_bytes    = next_num_rows / 8 + 1;
            needed_bytes    = 4 + next_data_size * sizeof(int32_t) + bitmap_bytes;
        }

        if (value.is_int32()) {
            set_bitmap(bitmap, num_rows);
            data.emplace_back(value.get_int32());
        } else if (value.is_none()) {
            unset_bitmap(bitmap, num_rows);
        } else {
            throw std::runtime_error("wrong type for INT32 column");
        }
        ++num_rows;
    }

    void finalize() {
        if (num_rows > 0) 
            save_page();
    }
};

/* Decodes strings from value_t, buffers them into pages,
 * and saves them into the given column */
struct ColumnVarchar {
    Column& column;
    const Plan& plan;

    uint16_t                num_rows = 0;
    std::vector<uint8_t>    data;
    std::vector<uint16_t>   offsets;
    std::vector<uint8_t>    bitmap;

    ColumnVarchar(Column& col, const Plan& p) : column(col), plan(p) {
        data.reserve(8192);
        offsets.reserve(4096);
        bitmap.reserve(512);
    }

    std::string decode_string(const value_t& val) const {
        uint16_t table_id   = val.get_table_id();
        uint16_t column_id  = val.get_column_id();
        uint16_t page_id    = val.get_page_id();
        uint16_t offset_id  = val.get_offset();

        const std::vector<Page*>& pages = plan.inputs[table_id].columns[column_id].pages;
        std::string ret_val;

        if (offset_id) { 
            auto* page          = pages[page_id]->data;
            auto num_rows       = *reinterpret_cast<uint16_t*>(page);
            auto  num_non_null  = *reinterpret_cast<uint16_t*>(page + 2);
            auto* offset_begin  = reinterpret_cast<uint16_t*>(page + 4);
            auto* data_begin    = reinterpret_cast<char*>(page + 4 + num_non_null * 2);
            auto* string_begin  = data_begin;
            auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
            
            uint16_t data_idx = 0;
            for (uint16_t k = 0; k < num_rows; ++k) {
                if (get_bitmap(bitmap, k)) {
                    auto offset = offset_begin[data_idx++];
                    if (k + 1 == offset_id) {
                        ret_val.assign(string_begin, data_begin + offset);
                        break;
                    }
                    string_begin = data_begin + offset;
                }
            }
        } else { 
            bool first_page = true;
            while (1) {
                auto* page      = pages[page_id]->data;
                auto num_rows   = *reinterpret_cast<uint16_t*>(page);
                if (num_rows == 0xffff || num_rows == 0xfffe) {
                    auto    num_chars  = *reinterpret_cast<uint16_t*>(page + 2);
                    auto*   data_begin = reinterpret_cast<char*>(page + 4);

                    if (first_page) {
                        ret_val.assign(data_begin, data_begin + num_chars);
                        first_page = false;
                    } else {
                        ret_val.insert(ret_val.end(), data_begin, data_begin + num_chars);
                    }
                    ++page_id;
                } else {
                    break;
                }
            }
        }

        return ret_val;
    }

    void save_long_string(std::string_view data) {
        size_t offset     = 0;
        auto   first_page = true;

        while (offset < data.size()) {
            auto* page = column.new_page()->data;

            if (first_page) {
                *reinterpret_cast<uint16_t*>(page) = 0xffff;
                first_page                         = false;
            } else {
                *reinterpret_cast<uint16_t*>(page) = 0xfffe;
            }

            auto page_data_len = std::min(data.size() - offset, PAGE_SIZE - 4);
            *reinterpret_cast<uint16_t*>(page + 2) = page_data_len; 
            memcpy(page + 4, data.data() + offset, page_data_len);
            offset += page_data_len;
        }
    }

    void save_page() {
        auto* page                             = column.new_page()->data;
        *reinterpret_cast<uint16_t*>(page)     = num_rows;
        *reinterpret_cast<uint16_t*>(page + 2) = static_cast<uint16_t>(offsets.size());
        
        memcpy(page + 4, offsets.data(), offsets.size() * sizeof(uint16_t));  
        memcpy(page + 4 + offsets.size() * sizeof(uint16_t), data.data(), data.size());    
        memcpy(page + PAGE_SIZE - bitmap.size(), bitmap.data(), bitmap.size());
        
        num_rows = 0;
        data.clear();
        offsets.clear();
        bitmap.clear();
    }

    void append(const value_t& value) {
        if (value.is_none()) {
            uint16_t next_num_rows = num_rows + 1;
            size_t   bitmap_bytes  = next_num_rows / 8 + 1;
            size_t   needed_bytes  = 4 + offsets.size() * sizeof(uint16_t) + data.size() + bitmap_bytes;

            if (needed_bytes > PAGE_SIZE) 
                save_page();
            

            unset_bitmap(bitmap, num_rows);
            ++num_rows;
            return;
        }

        if (!value.is_varchar()) 
            throw std::runtime_error("VarcharColState: expected VARCHAR or NULL");


        std::string dec_str = decode_string(value);

        if (dec_str.size() > PAGE_SIZE - 7) {
            if (num_rows > 0) 
                save_page();

            save_long_string(dec_str);
        } else {
            size_t next_data_size  = data.size() + dec_str.size();
            size_t next_num_rows   = num_rows + 1;
            size_t bitmap_bytes    = next_num_rows / 8 + 1;
            size_t needed_bytes    = 4 + (offsets.size() + 1) * sizeof(uint16_t) + next_data_size + bitmap_bytes;

            if (needed_bytes > PAGE_SIZE) 
                save_page();

            set_bitmap(bitmap, num_rows);
            data.insert(data.end(), dec_str.begin(),  dec_str.end());
            offsets.emplace_back(static_cast<uint16_t>(data.size()));
            ++num_rows;
        }
    }

    void finalize() {
        if (num_rows > 0) 
            save_page();
    }
};

/* Root Column Builder
 * Input: joined rows (left_record + right_record). 
 * Keeps only the columns defined in output_attrs, and uses bindings
 * to map each output column to the correct internal vector (INT32 or varchar). */
struct ColumnBuilder {
    struct ColBinding {
        DataType type;
        int idx;
    };

    ColumnarTable                table;
    std::vector<ColBinding>      bindings;
    std::vector<ColumnINT32>     int32_cols;
    std::vector<ColumnVarchar>   varchar_cols;
    size_t                       total_rows = 0;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;

    ColumnBuilder(const std::vector<std::tuple<size_t, DataType>>& attrs, const Plan& plan) : output_attrs(attrs) {
        table.num_rows = 0;
        table.columns.reserve(output_attrs.size());
        bindings.reserve(output_attrs.size());

        for (auto& [_, type] : output_attrs) {
            table.columns.emplace_back(type);
            Column& col = table.columns.back();

            switch (type) {
                case DataType::INT32: {
                    int idx = static_cast<int>(int32_cols.size());
                    int32_cols.emplace_back(col);
                    bindings.push_back({ DataType::INT32, idx });
                    break;
                }
                case DataType::VARCHAR: {
                    int idx = static_cast<int>(varchar_cols.size());
                    varchar_cols.emplace_back(col, plan);
                    bindings.push_back({ DataType::VARCHAR, idx });
                    break;
                }
                default: 
                    throw std::runtime_error("ColumnBuilder: Unsupported DataType at root!");
            }
        }
    }

    void append(const std::vector<value_t>& left_record, const std::vector<value_t>& right_record) {
        for (size_t idx = 0; idx < output_attrs.size(); ++idx) {
            const auto& [col_idx, type] = output_attrs[idx];
            
            bool from_left = col_idx < left_record.size();
            const value_t* value = from_left ? &left_record[col_idx] : &right_record[col_idx - left_record.size()];

            auto& binding = bindings[idx];
            switch (binding.type) {
                case DataType::INT32:
                    int32_cols[binding.idx].append(*value);
                    break;
                case DataType::VARCHAR:
                    varchar_cols[binding.idx].append(*value);
                    break;
                default:
                    throw std::runtime_error("ColumnBuilder: Unsupported DataType at root!");
            }
        }
        ++total_rows;
    }

    ColumnarTable finalize() {
        for (auto& col: int32_cols) 
            col.finalize();

        for (auto& col: varchar_cols) 
            col.finalize();

        table.num_rows = total_rows;
        return std::move(table);
    }
};

struct RootJoinAlgorithm {
    bool                                             build_left;
    ExecuteResult&                                   left;
    ExecuteResult&                                   right;
    ColumnarTable&                                   results; 
    const Plan&                                            plan;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;

    auto run() {
        #if (defined(RH) + defined(CK) + defined(HS)) == 0 || (defined(RH) + defined(CK) + defined(HS)) > 1
            std::unordered_map<int32_t, std::vector<size_t>> hash_table;
        #elif defined(RH)
            RobinHood::RobinHoodHT<int32_t, std::vector<size_t>, HashClass::TinyHash<int32_t>> hash_table((build_left) ? left.size() : right.size());
        #elif defined(CK)
            Cuckoo::CuckooHT<int32_t, std::vector<size_t>, HashClass::Hasher<int32_t>, HashClass::FastHash<int32_t>> hash_table((build_left) ? left.size() : right.size());
        #elif defined(HS)
            Hopschotch::HopschotchHT<int32_t, std::vector<size_t>, HashClass::Hasher<int32_t>> hash_table((build_left) ? left.size() : right.size());
        #endif

        ExecuteResult& first = (build_left) ? left : right;
        size_t first_col = (build_left) ? left_col : right_col;
        ExecuteResult& second = (build_left) ? right : left;
        size_t second_col = (build_left) ? right_col : left_col;
        namespace views = ranges::views;

        for (auto&& [idx, record]: first | views::enumerate) {
            const value_t& val = record[first_col]; 
            if (val.is_int32()) {
                const int32_t key = val.get_int32();
                if (auto itr = hash_table.find(key); itr == hash_table.end()) {
                    hash_table.emplace(key, std::vector<size_t>(1, idx));
                } else {
                    itr->second.push_back(idx);
                }
            } else if (!val.is_none()) {
                throw std::runtime_error("wrong type of field");
            }
        }

        ColumnBuilder  colBuilder(output_attrs, plan);
        for (auto& second_record: second) {
            const value_t& val = second_record[second_col]; 
            if (val.is_int32()) {
                const int32_t key = val.get_int32();
                if (auto itr = hash_table.find(key); itr != hash_table.end()) {
                    for (auto first_idx: itr->second) {
                        auto& left_record = (build_left) ? first[first_idx] : second_record;
                        auto& right_record = (build_left) ? second_record : first[first_idx];
                        
                        colBuilder.append(left_record, right_record);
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
    std::vector<std::vector<value_t>> results(table.num_rows, std::vector<value_t>(output_attrs.size()));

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
                            results[row_idx++][column_idx] = value_t(value);
                            if (!results[row_idx-1][column_idx].is_int32()) {
                                throw std::runtime_error("should not be none");
                            }
                        } else {
                            ++row_idx;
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
                        results[row_idx++][column_idx] = value_t(table_id, in_col_idx, page_id, 0);
                    } else if (!(num_rows == 0xfffe)) {
                        auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
                        for (uint16_t i = 0; i < num_rows; ++i) {
                            if (get_bitmap(bitmap, i)) {
                                if (row_idx >= table.num_rows) {
                                    throw std::runtime_error("row_idx");
                                }
                                results[row_idx++][column_idx] = value_t(table_id, in_col_idx, page_id, i + 1);
                            } else {
                                ++row_idx;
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
    auto ret        = execute_root_impl(plan, plan.root);
    auto ret_types  = plan.nodes[plan.root].output_attrs
                   | views::transform([](const auto& v) { return std::get<1>(v); })
                   | ranges::to<std::vector<DataType>>();
    return ret; 
}

void* build_context() {
    return nullptr;
}

void destroy_context([[maybe_unused]] void* context) {}

} // namespace Contest