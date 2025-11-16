#pragma once

struct value_t {
private:
    enum { INT32, VARCHAR, NONE } type;
    union { int32_t int32_value; uint64_t string_value; } val;

public:
    value_t() 
    : type(NONE) {}
    
    value_t(int32_t v)
    : type(INT32) { 
        val.int32_value = v; 
    }

    value_t(uint16_t table_id, uint16_t column_id, uint16_t page_id, uint16_t off) 
    : type(VARCHAR) { 
        val.string_value = (static_cast<uint64_t>(table_id) << 48) |
                           (static_cast<uint64_t>(column_id) << 32) |
                           (static_cast<uint64_t>(page_id) << 16) |
                           static_cast<uint64_t>(off);
    }

    bool is_int32() const { 
        return type == INT32; 
    }

    bool is_varchar() const { 
        return type == VARCHAR; 
    }

    bool is_none() const { 
        return type == NONE; 
    }

    int32_t get_int32() const {
        if (type != INT32) 
            throw std::runtime_error("Not an INT32 value");
        return val.int32_value;
    }

    int64_t get_varchar() const {
        if (type != VARCHAR) 
            throw std::runtime_error("Not a VARCHAR value");
        return val.string_value;
    }

    uint16_t get_table_id() const {
        if (type != VARCHAR) 
            throw std::runtime_error("Not a VARCHAR value");
        return static_cast<uint16_t>(val.string_value >> 48);
    }

    uint16_t get_column_id() const {
        if (type != VARCHAR) 
            throw std::runtime_error("Not a VARCHAR value");
        return static_cast<uint16_t>((val.string_value >> 32) & 0xFFFF);
    }

    uint16_t get_page_id() const {
        if (type != VARCHAR) 
            throw std::runtime_error("Not a VARCHAR value");
        return static_cast<uint16_t>((val.string_value >> 16) & 0xFFFF);
    }

    uint16_t get_offset() const {
        if (type != VARCHAR) 
            throw std::runtime_error("Not a VARCHAR value");
        return static_cast<uint16_t>(val.string_value & 0xFFFF);
    }
};