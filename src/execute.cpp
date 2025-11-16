#include <hardware.h>
#include <plan.h>
#include <table.h>
#include <inner_column.h>

#include "robin_hood.h"
#include "cuckoo.h"
#include "hopschotch.h"
#include "hash_class.h"
#include "myTypes.h"

namespace Contest {

using ExecuteResult = std::vector<std::vector<value_t>>;
ExecuteResult execute_intermediate_impl(const Plan& plan, size_t node_idx);

bool get_bitmap(const uint8_t* bitmap, uint16_t idx) {
    auto byte_idx = idx / 8;
    auto bit      = idx % 8;
    return bitmap[byte_idx] & (1u << bit);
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

struct RootJoinAlgorithm {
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

ExecuteResult execute_root_hash_join(const Plan&          plan, 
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

    RootJoinAlgorithm root_join_algorithm{.build_left = join.build_left,
        .left                                = left,
        .right                               = right,
        .results                             = results,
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

ExecuteResult execute_root_impl(const Plan& plan, size_t node_idx) {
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

    std::vector<std::vector<Data>> ret_converted(ret.size(), std::vector<Data>(ret_types.size(), std::monostate{}));
    for (size_t i = 0; i < ret.size(); ++i) {
        for (size_t j = 0; j < ret_types.size(); ++j) {
            if (ret_types[j] == DataType::INT32) {
                ret_converted[i][j].emplace<int32_t>(ret[i][j].get_int32());
                continue;
            }

            value_t val = ret[i][j];
            uint16_t table_id = val.get_table_id();
            uint16_t column_id = val.get_column_id();
            uint16_t page_id = val.get_page_id();
            uint16_t offset_id = val.get_offset();

            const std::vector<Page*>& pages = plan.inputs[table_id].columns[column_id].pages;
            if (offset_id) { // short string
                auto* page = pages[page_id]->data;
                auto num_rows = *reinterpret_cast<uint16_t*>(page);
                auto  num_non_null = *reinterpret_cast<uint16_t*>(page + 2);
                auto* offset_begin = reinterpret_cast<uint16_t*>(page + 4);
                auto* data_begin   = reinterpret_cast<char*>(page + 4 + num_non_null * 2);
                auto* string_begin = data_begin;
                auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
                
                uint16_t data_idx = 0;
                for (uint16_t k = 0; k < num_rows; ++k) {
                    if (get_bitmap(bitmap, k)) {
                        auto        offset = offset_begin[data_idx++];
                        if (k + 1 == offset_id) {
                            std::string value{string_begin, data_begin + offset};
                            ret_converted[i][j].emplace<std::string>(std::move(value));
                            break;
                        }
                        string_begin = data_begin + offset;
                    }
                }
            } else { 
                while (1) {
                    auto* page = pages[page_id]->data;
                    auto num_rows = *reinterpret_cast<uint16_t*>(page);
                    if (num_rows == 0xffff) {
                        auto        num_chars  = *reinterpret_cast<uint16_t*>(page + 2);
                        auto*       data_begin = reinterpret_cast<char*>(page + 4);
                        std::string value{data_begin, data_begin + num_chars};
                        ret_converted[i][j] = std::move(value);
                    } else if (num_rows == 0xfffe) {
                        auto  num_chars  = *reinterpret_cast<uint16_t*>(page + 2);
                        auto* data_begin = reinterpret_cast<char*>(page + 4);
                        std::string& current_string = std::get<std::string>(ret_converted[i][j]);
                        current_string.insert(current_string.end(), data_begin, data_begin + num_chars);
                    }
                    else {
                        break;
                    }
                    page_id++;
                }
            }
        }
    }
    Table table{std::move(ret_converted), std::move(ret_types)};
    return table.to_columnar();
}

void* build_context() {
    return nullptr;
}

void destroy_context([[maybe_unused]] void* context) {}

} // namespace Contest