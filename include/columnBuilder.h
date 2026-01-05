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

    void set_val(size_t idx, value_t val) {
        if (pages.size() * values_per_page <= idx)
            add_new_page();
        size_t page_id = idx / values_per_page;
        size_t offset  = idx % values_per_page;
        auto* base = reinterpret_cast<value_t*>(pages[page_id]->data);
        base[offset] = val;
    }

    value_t get_val(size_t idx, const Plan& plan) {
        if (!is_idx) {
            size_t page_id = idx / values_per_page;
            size_t offset  = idx % values_per_page;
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

    void reserve_pages(size_t num_rows) {
        this->pages.reserve(num_rows / values_per_page + num_rows % values_per_page);        
    }
    
    void add_new_page(void) {
        auto ret = new MyPage;
        pages.push_back(ret);
    }

    void set_idx(size_t idx_table_id, size_t idx_column_id) {
        this->idx_table_id = idx_table_id;
        this->idx_column_id = idx_column_id;
        this->is_idx = true;
    }    

    size_t total_pages(const Plan& plan) {
        return (is_idx) ? plan.inputs[idx_table_id].columns[idx_column_id].pages.size()
                        : pages.size();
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

    void set_val(size_t idx, size_t column, value_t val) {
        if (idx >= num_rows)
            num_rows++;
        columns[column].set_val(idx, val);
    }

    value_t get_val(size_t idx, size_t column) {
        return columns[column].get_val(idx, plan);
    }

    void set_idx(size_t column, size_t idx_table_id, size_t idx_column_id) {
        columns[column].set_idx(idx_table_id, idx_column_id);
    }

    void reserve_pages(size_t column_idx, size_t num_rows) {
        this->num_rows = num_rows;
        columns[column_idx].reserve_pages(num_rows);
    }
    
};

inline bool get_bitmap(const uint8_t* bitmap, uint16_t idx) {
    auto byte_idx = idx / 8;
    auto bit      = idx % 8;
    return bitmap[byte_idx] & (1u << bit);
}

inline void set_bitmap(std::vector<uint8_t>& bitmap, uint16_t idx) {
    while (bitmap.size() < idx / 8 + 1) {
        bitmap.emplace_back(0);
    }
    auto byte_idx     = idx / 8;
    auto bit          = idx % 8;
    bitmap[byte_idx] |= (1u << bit);
}

inline void unset_bitmap(std::vector<uint8_t>& bitmap, uint16_t idx) {
    while (bitmap.size() < idx / 8 + 1) {
        bitmap.emplace_back(0);
    }
    auto byte_idx     = idx / 8;
    auto bit          = idx % 8;
    bitmap[byte_idx] &= ~(1u << bit);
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

    ColumnBuilder(const std::vector<std::tuple<size_t, DataType>>& attrs,const Plan& plan) 
                : output_attrs(attrs) {
        
        table.num_rows = 0;
        table.columns.reserve(output_attrs.size());
        
        bindings.reserve(output_attrs.size());
        int32_cols.reserve(output_attrs.size());
        varchar_cols.reserve(output_attrs.size());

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

    void append(MyColumnarTable& left, MyColumnarTable& right, size_t left_row, size_t right_row) {
        
        int left_input_cols = left.columns.size();
        for (size_t idx = 0; idx < output_attrs.size(); ++idx) {
            const auto& [col_idx, type] = output_attrs[idx];
            bool from_left = col_idx < left_input_cols;
            value_t value = from_left ? left.get_val(left_row, col_idx) : right.get_val(right_row, col_idx - left_input_cols);
            auto& binding = bindings[idx];

            switch (binding.type) {
                case DataType::INT32:
                    int32_cols[binding.idx].append(value);
                    break;
                case DataType::VARCHAR:
                    varchar_cols[binding.idx].append(value);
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
