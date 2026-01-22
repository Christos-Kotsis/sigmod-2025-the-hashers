#pragma once
#include <vector>
#include <cstddef>

#include "myTypes.h"
#include "plan.h"

/* 
Intermediate results are stored in a column-store layout, 
with value_t values organized in pages of 8KB providing better cache locality.
*/
const int values_per_page{PAGE_SIZE / sizeof(value_t)};

struct alignas(value_t) MyPage {
    std::byte data[PAGE_SIZE];
};

struct Column_t {
    bool is_idx = false;
    std::vector<MyPage*> pages;
    size_t idx_table_id;
    size_t idx_column_id;

    Column_t() = default;

    Column_t(size_t idx_table_id, size_t idx_column_id) 
    :   idx_table_id(idx_table_id), 
        idx_column_id(idx_column_id),
        is_idx(true)
    {}

    ~Column_t() {
        if (!is_idx)
            for (auto p : pages)
                delete p;
    }

    // void set_val_idx(size_t idx, int32_t val) {
    //     if (pages.size() * values_per_page <= idx)
    //         pages.push_back(new MyPage);        
    //     size_t page_id = idx >> 10;
    //     size_t offset  = idx & (values_per_page - 1);
    //     auto* base = reinterpret_cast<value_t*>(pages[page_id]->data);
    //     base[offset] = value_t(val);
    // }

    void set_val(size_t idx, value_t val) {
        if (pages.size() * values_per_page <= idx)
            pages.push_back(new MyPage);        
        size_t page_id = idx >> 10;
        size_t offset  = idx & (values_per_page - 1);
        auto* base = reinterpret_cast<value_t*>(pages[page_id]->data);
        base[offset] = val;
    }

    value_t get_val(size_t idx, const Plan& plan) {
        if (!is_idx) {
            size_t page_id = idx >> 10;
            size_t offset  = idx & (values_per_page - 1);
            auto* base = reinterpret_cast<value_t*>(pages[page_id]->data);
            return base[offset];
        } else {
            size_t page_idx = idx / 1984;
            size_t page_offset = idx % 1984;
            Page* p = plan.inputs[idx_table_id].columns[idx_column_id].pages[page_idx];
            uint32_t* data = reinterpret_cast<uint32_t*>(p->data + 4);
            uint32_t val = data[page_offset];
            return value_t(val);
        }
    }

    int32_t get_val_idx(size_t idx, const Plan& plan) {
        size_t page_idx = idx / 1984;
        size_t page_offset = idx % 1984;
        Page* p = plan.inputs[idx_table_id].columns[idx_column_id].pages[page_idx];
        uint32_t* data = reinterpret_cast<uint32_t*>(p->data + 4);
        uint32_t val = data[page_offset];
        return val;
    }

    value_t get_val_colt(size_t idx) {
        size_t page_id = idx >> 10;
        size_t offset  = idx & (values_per_page - 1);
        auto* base = reinterpret_cast<value_t*>(pages[page_id]->data);
        return base[offset];
    }

    void set_idx(size_t idx_table_id, size_t idx_column_id) {
        this->idx_table_id = idx_table_id;
        this->idx_column_id = idx_column_id;
        this->is_idx = true;
    }    

    void reserve_pages(size_t num_rows) {
        size_t pages_to_reserve = ((num_rows >> 10) + ((num_rows & (values_per_page-1)) != 0));
        for (int i = 0; i < pages_to_reserve; i++)
            pages.push_back(new MyPage);
    }
};

struct MyColumnarTable {
    size_t              num_rows{0};
    std::vector<Column_t> columns;
    const Plan& plan;

    MyColumnarTable(const Plan& plan, size_t num_columns) 
    : plan(plan)
    {
        columns.reserve(num_columns);
        for (int i = 0; i < num_columns; i++)
            columns.push_back(Column_t());
    }

    void reserve_pages(size_t column_idx, size_t num_rows) {
        this->num_rows = num_rows;
        columns[column_idx].reserve_pages(num_rows);
    }

    void set_val(size_t idx, size_t column, value_t val) {
        if (idx >= num_rows)
            num_rows++;
        columns[column].set_val(idx, val);
    }

    value_t get_val(size_t idx, size_t column) {
        return columns[column].get_val(idx, plan);
    }

    int32_t get_val_idx(size_t idx, size_t column) {
        return columns[column].get_val_idx(idx, plan);
    }

    value_t get_val_colt(size_t idx, size_t column) {
        return columns[column].get_val_colt(idx);
    }

    void set_idx(size_t column, size_t idx_table_id, size_t idx_column_id) {
        columns[column].set_idx(idx_table_id, idx_column_id);
    }
    
};

inline bool get_bitmap(const uint8_t* bitmap, uint16_t idx) {
    auto byte_idx = idx / 8;
    auto bit      = idx % 8;
    return bitmap[byte_idx] & (1u << bit);
}