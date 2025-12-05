#include <catch2/catch_test_macros.hpp>

#include "myTypes.h"
#include "columnBuilder.h"

TEST_CASE("Empty", "[Empty]") {
    SECTION("Empty") {
        MyColumnarTable myTable(0, 0);
        REQUIRE(myTable.num_rows == 0);
        REQUIRE(myTable.columns.size() == 0);
    }
} 

TEST_CASE("One Element", "[One Element]") {
    SECTION("One Element") {
        MyColumnarTable myTable(1, 1);
        myTable.set_at(0, 0, value_t(42));

        REQUIRE(myTable.get_at(0, 0).get_int32() == 42);
        REQUIRE(myTable.num_rows == 1);
        REQUIRE(myTable.columns.size() == 1);
    }
}

TEST_CASE("Multiple elements", "[Multiple elements]") {
    SECTION("Multiple elements, One page") {
        MyColumnarTable myTable(100, 1);

        for (int i = 0; i < 100; i++) {
            myTable.set_at(i, 0, value_t(i));
            REQUIRE(myTable.get_at(i, 0).get_int32() == i);
        }
        
        REQUIRE(myTable.num_rows == 100);
        REQUIRE(myTable.columns.size() == 1);
    }

    SECTION("Multiple elements, multiple pages") {
        int size = values_per_page + 16;
        MyColumnarTable myTable(size, 1);

        for (int i = 0; i < size; i++) {
            myTable.set_at(i, 0, value_t(i));
            REQUIRE(myTable.get_at(i, 0).get_int32() == i);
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
        MyColumnarTable myTable(100, 4);

        for (int i = 0; i < 4; i++) 
            for (int j = 0; j < 100; j++) {
                myTable.set_at(j, i, value_t(j));
                REQUIRE(myTable.get_at(j, i).get_int32() == j);
            }
        
        REQUIRE(myTable.num_rows == 100);
        REQUIRE(myTable.columns.size() == 4);
    }

    SECTION("Multiple elements and columns, multiple pages") {
        int size = values_per_page + 16;
        MyColumnarTable myTable(size, 4);

        for (int i = 0; i < 4; i++) 
            for (int j = 0; j < size; j++) {
                myTable.set_at(j, i, value_t(j));
                REQUIRE(myTable.get_at(j, i).get_int32() == j);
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
