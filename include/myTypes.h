#pragma once

// if varchar:                    if int:
// 63-62: type(2 bits)            63-62: type(2 bits)
// 61-46: table_id(16 bits)       61-32: zeros (30 bits)
// 45-30: column_id(16 bits)      31-0 : int32 value(32 bits)
// 29-14: page_id(16 bits)
// 14-0: offset(14 bits)

#include <cstdint>
#include <stdexcept>
struct value_t {
private:

    uint64_t data;
    static constexpr uint64_t TYPE_NONE = 0ull;
    static constexpr uint64_t TYPE_INT = 1ull;
    static constexpr uint64_t TYPE_VARCHAR = 2ull;
    static constexpr uint64_t TYPE_SHIFT = 62;
    static constexpr uint64_t PAYLOAD_MASK = (1ull << TYPE_SHIFT) - 1ull;
    static constexpr uint64_t OFFSET_MASK = (1ull << 14) - 1ull;

public:
        
    value_t()
    : data(0) {}

    value_t(uint32_t v) 
    : data((TYPE_INT << TYPE_SHIFT) | (uint64_t)v) {}
    
    value_t(uint16_t table_id, uint16_t column_id, uint16_t page_id, uint16_t offset) {
        uint64_t off = uint64_t(offset) & OFFSET_MASK;
        uint64_t payload = (uint64_t(table_id) << 46) | (uint64_t(column_id) << 30) | (uint64_t(page_id) << 14) | uint64_t(off);
        data = (TYPE_VARCHAR << TYPE_SHIFT) | (payload & PAYLOAD_MASK);
    }                                                                                                                                                                                                      

    bool is_int32() const {
        return (data >> TYPE_SHIFT) == TYPE_INT;
    }

    bool is_varchar() const {
        return (data >> TYPE_SHIFT) == TYPE_VARCHAR;
    }

    bool is_none() const {
        return (data >> TYPE_SHIFT) == TYPE_NONE;
    }

    uint32_t get_int32() const {
        if (!is_int32()) 
            throw std::runtime_error("Not an INT32 value");
        return uint32_t(data & 0xffffffffull);
    }

    uint64_t get_varchar() const {
        if (!is_varchar()) 
            throw std::runtime_error("Not a VARCHAR value");
        return data & PAYLOAD_MASK;
    }

    uint16_t get_table_id() const {
        if (!is_varchar())
            throw std::runtime_error("Not a VARCHAR value");
        return uint16_t((data >> 46) & 0xFFFF);
    }

    uint16_t get_column_id() const {
        if (!is_varchar())
            throw std::runtime_error("Not a VARCHAR value");
        return uint16_t((data >> 30) & 0xFFFF);
    }

    uint16_t get_page_id() const {
        if (!is_varchar())
            throw std::runtime_error("Not a VARCHAR value");
        return uint16_t((data >> 14) & 0xFFFF);
    }

    uint16_t get_offset() const {
        if (!is_varchar())
            throw std::runtime_error("Not a VARCHAR value");
        return uint16_t(data & OFFSET_MASK);
    }

};