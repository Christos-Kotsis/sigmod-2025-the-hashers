#include <catch2/catch_test_macros.hpp>
#include "attribute.h"
#include "statement.h"
#include <cstddef>
#include <cstring>
#include <table.h>
#include <plan.h>
#include <vector>
#include <string.h>

#include "myTypes.h"
#include "columnBuilder.h"

TEST_CASE("Empty", "[Empty]") {
    SECTION("One Page INT32") {
        std::vector<std::tuple<size_t, DataType>> attrs;
        Plan plan;
        ColumnBuilder builder(attrs, plan);
        REQUIRE(builder.bindings.size() == 0);
        REQUIRE(builder.int32_cols.size() == 0);
        REQUIRE(builder.varchar_cols.size() == 0);
        REQUIRE(builder.total_rows == 0);
        builder.finalize();
    }
}

TEST_CASE("One Page", "[One Page]") {
    SECTION("One Page INT32") {
        std::vector<std::tuple<size_t, DataType>> attrs;
        attrs.emplace_back(0, DataType::INT32);
        
        Plan plan;
        plan.new_scan_node(0, attrs);
        
        std::vector<std::vector<Data>> data {  
            {1,},
            {2,},
            {3,},
        };
        std::vector<DataType> types{DataType::INT32};
        Table table(std::move(data), std::move(types));
        ColumnarTable table1 = table.to_columnar();
        plan.inputs.emplace_back(std::move(table1));
        
        // result of execute_scan for the first column
        MyColumnarTable dummy_right(plan, 0);

        MyColumnarTable result(plan, 1);
        result.reserve_pages(0, 3);
        result.set_val(0, 0, value_t(1));
        result.set_val(1, 0, value_t(2));
        result.set_val(2, 0, value_t(3));

        ColumnBuilder builder(attrs, plan);
            
        builder.append(result, dummy_right, 0, 0);
        ColumnINT32& col = builder.int32_cols[0];
        REQUIRE(col.num_rows == 1);
        REQUIRE(col.data[0] == 1);
        
        builder.append(result, dummy_right, 1, 0);
        REQUIRE(col.num_rows == 2);
        REQUIRE(col.data[1] == 2);

        builder.append(result, dummy_right, 2, 0);
        REQUIRE(col.num_rows == 3);
        REQUIRE(col.data[2] == 3);

        REQUIRE(col.bitmap[0] == 0x07);
        builder.finalize();
    }

    SECTION("One Page VARCHAR") {
        std::vector<std::tuple<size_t, DataType>> attrs;
        attrs.emplace_back(0, DataType::VARCHAR);
        
        Plan plan;
        plan.new_scan_node(0, attrs);
        
        std::vector<std::vector<Data>> data {  
            {std::string("1"),},
            {std::string("2"),},
            {std::string("3"),},
        };

        std::vector<DataType> types{DataType::VARCHAR};
        Table table(std::move(data), std::move(types));
        ColumnarTable table1 = table.to_columnar();
        plan.inputs.emplace_back(std::move(table1));
        
        // result of execute_scan for the first column
        MyColumnarTable dummy_right(plan, 0);

        MyColumnarTable result(plan, 1);
        result.reserve_pages(0, 3);
        result.set_val(0, 0, value_t(0, 0, 0, 1));
        result.set_val(1, 0, value_t(0, 0, 0, 2));
        result.set_val(2, 0, value_t(0, 0, 0, 3));

        ColumnBuilder builder(attrs, plan);

        builder.append(result, dummy_right, 0, 0);
        ColumnVarchar& col = builder.varchar_cols[0];
        
        REQUIRE(col.num_rows == 1);
        auto expected = std::string_view("1");
        REQUIRE(std::equal(col.data.begin(), col.data.begin() + col.offsets[0], expected.begin()));
        
        builder.append(result, dummy_right, 1, 0);
        REQUIRE(col.num_rows == 2);
        expected = std::string_view("2");
        REQUIRE(std::equal(col.data.begin() + col.offsets[0], col.data.begin() + col.offsets[1], expected.begin()));

        builder.append(result, dummy_right, 2, 0);
        REQUIRE(col.num_rows == 3);
        expected = std::string_view("3");
        REQUIRE(std::equal(col.data.begin() + col.offsets[1], col.data.begin() + col.offsets[2], expected.begin()));

        REQUIRE(col.bitmap[0] == 0x07);
        builder.finalize();
    }
}

TEST_CASE("Multiple Pages", "[Multiple Pages]") {
    SECTION("Multiple Pages INT32") {
        // [4] + [1984 * 4] + [ceil(1984/8) = 248]
        int ints_per_page = 1984;
        int bitmap_size_per_page = 248;
        int ints_to_insert = 2000;
        std::vector<std::tuple<size_t, DataType>> attrs;
        attrs.emplace_back(0, DataType::INT32);
        
        Plan plan;
        plan.new_scan_node(0, attrs);
        
        std::vector<std::vector<Data>> data; 
        for (int i = 0; i < ints_to_insert; i++) {
            data.emplace_back(std::vector<Data>{i,});
        }

        std::vector<DataType> types{DataType::INT32};
        Table table(std::move(data), std::move(types));
        ColumnarTable table1 = table.to_columnar();
        plan.inputs.emplace_back(std::move(table1));
        
        // result of execute_scan for the first column
        MyColumnarTable dummy_right(plan, 0);

        MyColumnarTable result(plan, 1);
        result.reserve_pages(0, ints_to_insert);
        for (int i = 0; i < ints_to_insert; i++) 
            result.set_val(i, 0, value_t(i));
        
        ColumnBuilder builder(attrs, plan);    
        for (int i = 0; i < ints_to_insert; i++) {
            if (i == ints_per_page) { // check first page
                ColumnINT32& col = builder.int32_cols[0];
                REQUIRE(col.num_rows == ints_per_page);
                for (int j = 0; j < ints_per_page; j++) 
                    REQUIRE(col.data[j] == j);
                for (int j = 0; j < bitmap_size_per_page; j++) 
                    REQUIRE(col.bitmap[j] == 0xff);
            }
            builder.append(result, dummy_right, i, 0);
        }

        // check second page
        ColumnINT32& col = builder.int32_cols[0];
        REQUIRE(col.num_rows == 16);
        for (int j = 0; j < 16; j++)
            REQUIRE(col.data[j] == j + ints_per_page);
        REQUIRE(col.bitmap[0] == 0xff);
        REQUIRE(col.bitmap[1] == 0xff);
        builder.finalize();
    }

    SECTION("Multiple Pages VARCHAR") {
        // 4 + [2620 * 2] + [2620 * 1] + [2620/8 = 328]
        int chars_per_page = 2620;
        int bitmap_size_per_page = 328;
        int chars_to_insert = 2620 + 16;
        
        std::vector<std::tuple<size_t, DataType>> attrs;
        attrs.emplace_back(0, DataType::VARCHAR);
        
        Plan plan;
        plan.new_scan_node(0, attrs);
        
        std::vector<std::vector<Data>> data; 
        for (int i = 0; i < chars_to_insert; i++) 
            data.emplace_back(std::vector<Data>{std::string("a"),});

        std::vector<DataType> types{DataType::VARCHAR};
        Table table(std::move(data), std::move(types));
        ColumnarTable table1 = table.to_columnar();
        plan.inputs.emplace_back(std::move(table1));
        
        // result of execute_scan for the first column
        MyColumnarTable dummy_right(plan, 0);

        MyColumnarTable result(plan, 1);
        result.reserve_pages(0, chars_to_insert);
        for (int i = 0; i < chars_to_insert; i++) { 
            if (i < chars_per_page)
                result.set_val(i, 0, value_t(0, 0, 0, i));
            else 
                result.set_val(i, 0, value_t(0, 0, 1, i - chars_per_page));
        }
        
        ColumnBuilder builder(attrs, plan);    
        auto expected = std::string_view("a");
        for (int i = 0; i < chars_to_insert; i++) {
            if (i == chars_per_page) { // check first page
                ColumnVarchar& col = builder.varchar_cols[0];
                REQUIRE(col.num_rows == chars_per_page);

                size_t current_offset = 0;
                auto tmp = col.data.begin();
                for (int j = 0; j < chars_per_page; j++) {
                    REQUIRE(std::equal(tmp, col.data.begin() + current_offset, expected.begin()));
                    tmp = col.data.begin() + current_offset;
                    current_offset = col.offsets[j];
                }

                for (int j = 0; j < bitmap_size_per_page-1; j++) 
                    REQUIRE(col.bitmap[j] == 0xff);

                REQUIRE(col.bitmap[bitmap_size_per_page-1] == 0x0f); // last pos is not full
            }
            builder.append(result, dummy_right, i, 0);
        }

        // check second page
        ColumnVarchar& col = builder.varchar_cols[0];
        REQUIRE(col.num_rows == 16);
        
        size_t current_offset = 0;
        auto tmp = col.data.begin();
        for (int j = 0; j < 16; j++) {
            REQUIRE(std::equal(tmp, col.data.begin() + current_offset, expected.begin()));
            tmp = col.data.begin() + current_offset;
            current_offset = col.offsets[j];
        }

        REQUIRE(col.bitmap[0] == 0xff);
        REQUIRE(col.bitmap[1] == 0xff);
        builder.finalize();
    }
}

TEST_CASE("Long Strings", "[Long Strings]") {
    SECTION("Long Strings") {
        std::vector<std::tuple<size_t, DataType>> attrs;
        attrs.emplace_back(0, DataType::VARCHAR);
        
        Plan plan;
        plan.new_scan_node(0, attrs);
        
        std::vector<std::vector<Data>> data;
        std::string s;
        s.reserve(PAGE_SIZE);
        while (s.size() < PAGE_SIZE) 
            s += "a";
        data.emplace_back(std::vector<Data>{s,});

        std::vector<DataType> types{DataType::VARCHAR};
        Table table(std::move(data), std::move(types));
        ColumnarTable table1 = table.to_columnar();
        plan.inputs.emplace_back(std::move(table1));
        
        // result of execute_scan for the first column
        MyColumnarTable dummy_right(plan, 0);

        MyColumnarTable result(plan, 1);
        result.reserve_pages(0, 1);
        result.set_val(0, 0, value_t(0, 0, 0, 0));

        ColumnBuilder builder(attrs, plan);
        builder.append(result, dummy_right, 0, 0);
        
        ColumnVarchar& col = builder.varchar_cols[0];
        Column& table_column = col.column;
        std::vector<Page*>& pages = table_column.pages;

        REQUIRE(pages.size() == 2);
        uint16_t nr = *(uint16_t*)(pages[0]->data);
        REQUIRE(nr == 0xffff);
        nr = *(uint16_t*)(pages[1]->data);
        REQUIRE(nr == 0xfffe);

        auto tmp = reinterpret_cast<const char*>(pages[0]->data);
        REQUIRE(std::equal(tmp + 4, tmp + PAGE_SIZE , s.begin()));
        tmp = reinterpret_cast<const char*>(pages[1]->data);
        REQUIRE(std::equal(tmp + 4, tmp + 8 , s.begin()));
        
        builder.finalize();
    }
}
