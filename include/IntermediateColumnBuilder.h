#pragma once
#include <vector>
#include <tuple>
#include <cstddef>

#include "myTypes.h"

struct IntermediateColumnBuilder {

    struct IntermediateColBinding {
        bool  from_left;    
        size_t col_index;
    };

    my_column_store output;
    std::vector<IntermediateColBinding> bindings;
    size_t total_rows = 0;

    IntermediateColumnBuilder(const std::vector<std::tuple<size_t, DataType>>& output_attrs,size_t left_num_cols,size_t right_num_cols){
        output.cols.reserve(output_attrs.size());

        for (auto& [_, type] : output_attrs) {
            output.cols.emplace_back(column_t{});
        }

        bindings.reserve(output_attrs.size());
        for (size_t i = 0; i < output_attrs.size(); i++) {
            auto [idx, type] = output_attrs[i];
            if (idx < left_num_cols) {
                bindings.push_back({true, idx});
            } else {
                bindings.push_back({false, idx - left_num_cols});
            }
        }
    }

    void append(const my_column_store& left, const my_column_store& right, size_t left_row_idx, size_t right_row_idx) {
        for (size_t out_col = 0; out_col < bindings.size(); out_col++) {
            const auto& binding = bindings[out_col];
            value_t value = binding.from_left ? left.cols[binding.col_index].get(left_row_idx) 
                                              : right.cols[binding.col_index].get(right_row_idx);
            output.cols[out_col].append(value);
        }
        total_rows++;
    }

    my_column_store finalize() {
        return std::move(output);
    }
};
