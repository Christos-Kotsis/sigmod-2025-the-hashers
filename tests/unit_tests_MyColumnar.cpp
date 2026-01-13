#include <catch2/catch_test_macros.hpp>
#include "attribute.h"
#include "statement.h"

#include "myTypes.h"
#include "columnBuilder.h"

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
    SECTION("Empty") {
        Plan plan;
        MyColumnarTable myTable(plan, 0);
        myTable.reserve_pages(0,0);
        REQUIRE(myTable.num_rows == 0);
        REQUIRE(myTable.columns.size() == 0);
    }
} 

TEST_CASE("One Element", "[One Element]") {
    SECTION("One Element") {
        Plan plan;
        MyColumnarTable myTable(plan, 1);
        myTable.reserve_pages(0, 1);
        
        myTable.set_val(0, 0, value_t(42));

        REQUIRE(myTable.get_val(0, 0).get_int32() == 42);
        REQUIRE(myTable.num_rows == 1);
        REQUIRE(myTable.columns.size() == 1);
    }
}

TEST_CASE("Multiple elements", "[Multiple elements]") {
    SECTION("Multiple elements, One page") {
        Plan plan;
        MyColumnarTable myTable(plan, 1);
        myTable.reserve_pages(0, 100);

        for (int i = 0; i < 100; i++) {
            myTable.set_val(i, 0, value_t(i));
            REQUIRE(myTable.get_val(i, 0).get_int32() == i);
        }
        
        REQUIRE(myTable.num_rows == 100);
        REQUIRE(myTable.columns.size() == 1);
    }

    SECTION("Multiple elements, multiple pages") {
        int size = values_per_page + 16;

        Plan plan;
        MyColumnarTable myTable(plan, 1);
        myTable.reserve_pages(0, size);

        for (int i = 0; i < size; i++) {
            myTable.set_val(i, 0, value_t(i));
            REQUIRE(myTable.get_val(i, 0).get_int32() == i);
        }
        REQUIRE(myTable.columns[0].pages.size() == 2);

        auto* base = reinterpret_cast<value_t*>(myTable.columns[0].pages[1]->data);
        for (int i = values_per_page; i < size; i++) 
            REQUIRE(base[i - values_per_page].get_int32() == i);

        REQUIRE(myTable.num_rows == size);
        REQUIRE(myTable.columns.size() == 1);
    }
}

TEST_CASE("Multiple elements and columns", "[Multiple elements and columns]") {
    SECTION("Multiple elements and columns, One page") {

        Plan plan;
        MyColumnarTable myTable(plan, 4);
        
        for (int i = 0; i < 4; i++) {
            myTable.reserve_pages(i, 100);
            for (int j = 0; j < 100; j++) {
                myTable.set_val(j, i, value_t(j));
                REQUIRE(myTable.get_val(j, i).get_int32() == j);
            }
        }
        
        REQUIRE(myTable.num_rows == 100);
        REQUIRE(myTable.columns.size() == 4);
    }

    SECTION("Multiple elements and columns, multiple pages") {
        int size = values_per_page + 16;

        Plan plan;
        MyColumnarTable myTable(plan, 4);
        
        for (int i = 0; i < 4; i++) {
            myTable.reserve_pages(i, size);
            for (int j = 0; j < size; j++) {
                myTable.set_val(j, i, value_t(j));
                REQUIRE(myTable.get_val(j, i).get_int32() == j);
            }
        }
        
        for (int i = 0; i < 4; i++) 
            REQUIRE(myTable.columns[i].pages.size() == 2);

        for (int i = 0; i < 4; i++) {
            auto* base = reinterpret_cast<value_t*>(myTable.columns[i].pages[1]->data);
            for (int j = values_per_page; j < size; j++) 
                REQUIRE(base[j - values_per_page].get_int32() == j);
        }

        REQUIRE(myTable.num_rows == size);
        REQUIRE(myTable.columns.size() == 4);
    }
}

TEST_CASE("Indexing", "[Indexing]") {
    SECTION("Single column indexing") {
        std::vector<std::tuple<size_t, DataType>> attrs;
        attrs.emplace_back(0, DataType::INT32);
        
        Plan plan;
        plan.new_scan_node(0, attrs);
        
        std::vector<std::vector<Data>> data; 
        for (int i = 0; i < 1984; i++) {
            data.emplace_back(std::vector<Data>{i,});
        }

        std::vector<DataType> types{DataType::INT32};
        Table table(std::move(data), std::move(types));
        ColumnarTable table1 = table.to_columnar();
        plan.inputs.emplace_back(std::move(table1));

        MyColumnarTable mycolumnar(plan, 1);
        mycolumnar.set_idx(0, 0, 0);

        for (int i = 0; i < 1984; i++) 
            REQUIRE(mycolumnar.get_val(i, 0).get_int32() == i);
    }

    SECTION("Multiple columns indexing") {
        std::vector<std::tuple<size_t, DataType>> attrs;
        for (int i = 0; i < 5; i++)
            attrs.emplace_back(i, DataType::INT32);

        Plan plan;
        plan.new_scan_node(0, attrs);
        
        std::vector<std::vector<Data>> data; 
        for (int i = 0; i < 19840; i++) {
            data.emplace_back(std::vector<Data>{i, i+1, i+2, i+3, i+4});
        }

        std::vector<DataType> types;
        for (int i = 0; i < 5; i++)
            types.push_back(DataType::INT32);

        Table table(std::move(data), std::move(types));
        ColumnarTable table1 = table.to_columnar();
        plan.inputs.emplace_back(std::move(table1));

        MyColumnarTable mycolumnar(plan, 5);
        for (int i = 0; i < 5; i++)
            mycolumnar.set_idx(i, 0, i);

        for (int j = 0; j < 5; j++)
            for (int i = 0; i < 19840; i++) 
                REQUIRE(mycolumnar.get_val(i, j).get_int32() == i+j);
    }

    SECTION("Multiple columns, indexing and regular"){
        std::vector<std::tuple<size_t, DataType>> attrs;
        for (int i = 0; i < 5; i++)
            attrs.emplace_back(i, DataType::INT32);

        Plan plan;
        plan.new_scan_node(0, attrs);
        
        std::vector<std::vector<Data>> data; 
        for (int i = 0; i < 19840; i++) {
            if (i % 2 == 0)
                data.emplace_back(std::vector<Data>{i, i+1, i+2, i+3, i+4});
            else 
                data.emplace_back(std::vector<Data>{i, i+1, i+2});
        }

        std::vector<DataType> types;
        for (int i = 0; i < 5; i++)
            types.push_back(DataType::INT32);

        Table table(std::move(data), std::move(types));
        ColumnarTable table1 = table.to_columnar();
        plan.inputs.emplace_back(std::move(table1));

        MyColumnarTable mycolumnar(plan, 5);
        for (int i = 0; i < 3; i++)
            mycolumnar.set_idx(i, 0, i);

        mycolumnar.reserve_pages(3, 19840);
        mycolumnar.reserve_pages(4, 19840);

        for (int i = 0; i < 19840; i++) {
            if (i % 2 == 0) {
                mycolumnar.set_val(i, 3, value_t(i+3)); 
                mycolumnar.set_val(i, 4, value_t(i+4));
            }
            else {
                mycolumnar.set_val(i, 3, value_t()); 
                mycolumnar.set_val(i, 4, value_t());
            }
        }

        for (int i = 0; i < 19840; i++) {
            if (i % 2 == 0) {
                for (int j = 0; j < 5; j++)
                    REQUIRE(mycolumnar.get_val(i, j).get_int32() == i+j);
            }
            else {
                for (int j = 0; j < 3; j++) 
                    REQUIRE(mycolumnar.get_val(i, j).get_int32() == i+j);
                for (int j = 3; j < 5; j++)
                    REQUIRE(mycolumnar.get_val(i, j).is_none());
            }

        }
    }
}
