#pragma once

struct value_t {
private:

    enum { INT32, VARCHAR, NONE } type;
    union { uint32_t int32_value; uint64_t string_value; } val;
    
public:
    
    value_t() 
    : type(NONE) {}
    
    value_t(uint32_t v)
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

    uint32_t get_int32() const {
        if (type != INT32) 
            throw std::runtime_error("Not an INT32 value");
        return val.int32_value;
    }

    uint64_t get_varchar() const {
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

struct column_t{

    static constexpr size_t VALUES_PER_PAGE = 4096;

    struct page_t{
        value_t values[VALUES_PER_PAGE];
        size_t count = 0;
    };

    std::vector<page_t*> pages;

    column_t() = default;

    column_t(column_t&& other) noexcept
            : pages(std::move(other.pages)){
        other.pages.clear();
    }
    column_t& operator=(column_t&& other) noexcept{
        if(this != &other){
            for (auto p : pages) delete p;
            pages = std::move(other.pages);
            other.pages.clear();
        }
        return *this;
    }

    column_t(const column_t&) = delete;
    column_t& operator=(const column_t&) = delete;

    ~column_t(){
        for (page_t* p : pages) delete p;
    }

    void append(const value_t& v){
        if(pages.empty() || pages.back()->count == VALUES_PER_PAGE){
            pages.push_back(new page_t());
        }
        page_t* p = pages.back();
        p->values[p->count++] = v;
    }

    value_t get(size_t idx) const{
        size_t page_idx = idx / VALUES_PER_PAGE;
        size_t offset   = idx % VALUES_PER_PAGE;
        return pages[page_idx]->values[offset];
    }

    size_t size() const{
        if (pages.empty()) return 0;
        size_t sum = (pages.size() - 1) * VALUES_PER_PAGE;
        sum += pages.back()->count;
        return sum;
    }

    bool empty() const{
        return size() == 0;
    }
};

struct my_column_store {

    std::vector<column_t> cols;

    my_column_store() = default;
    explicit my_column_store(size_t num_cols) : cols(num_cols) {}

    my_column_store(my_column_store&&) noexcept = default;
    my_column_store& operator=(my_column_store&&) noexcept = default;

    my_column_store(const my_column_store&) = delete;
    my_column_store& operator=(const my_column_store&) = delete;

    size_t num_rows() const{
        if(cols.empty()){
            return 0;
        }
        return cols[0].size();
    }

};