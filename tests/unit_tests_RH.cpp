#include <catch2/catch_test_macros.hpp>
#include "robin_hood.h"
#include "hash_class.h"

TEST_CASE("Emplace", "[emplace]") {
    RobinHood::RobinHoodHT<int, int, HashClass::IntIdentityHasher> hash_table_int(4);
    RobinHood::RobinHoodHT<double, double> hash_table_double(4);
    RobinHood::RobinHoodHT<int, const char*, HashClass::IntIdentityHasher> hash_table_string(4);

    SECTION("Simple insertions") {
        hash_table_int.emplace(1, 10);
        REQUIRE(hash_table_int.get_total_occupied() == 1);

        hash_table_double.emplace(1.3, 3.4);
        REQUIRE(hash_table_double.get_total_occupied() == 1);
        
        hash_table_string.emplace(1, "Hello");
        REQUIRE(hash_table_string.get_total_occupied() == 1);
    }

    SECTION("Inserting multiple unique keys") {
        hash_table_int.emplace(1, 100);
        hash_table_int.emplace(2, 200);
        hash_table_int.emplace(3, 300);
        REQUIRE(hash_table_int.get_total_occupied() == 3);

        hash_table_double.emplace(1.1, 10.30);
        hash_table_double.emplace(2.2, 20.30);
        hash_table_double.emplace(3.3, 30.30);
        REQUIRE(hash_table_double.get_total_occupied() == 3);

        hash_table_string.emplace(1, "example1");
        hash_table_string.emplace(2, "example2");
        hash_table_string.emplace(3, "example3");
        REQUIRE(hash_table_string.get_total_occupied() == 3);
    }

    SECTION("Same hash") {
        RobinHood::RobinHoodHT<int, int, HashClass::IntIdentityHasher> hash_table(5);
        int size = hash_table.get_array_size();
        for (int i = 0; i < 5; i++) 
            hash_table.emplace(i*size, i + 100);            

        REQUIRE(hash_table.get_total_occupied() == 5);
        for (int i = 0; i < 5; i++) 
            REQUIRE(hash_table.get_psl(i*size) == i);   
    }

    SECTION("wrap-around") {
        RobinHood::RobinHoodHT<int, int, HashClass::IntIdentityHasher> hash_table(4);
        hash_table.emplace(6, 10);  
        hash_table.emplace(7, 11);  
        hash_table.emplace(14, 12);
        REQUIRE(hash_table.get_total_occupied() == 3);

        REQUIRE(hash_table.get_psl(6) == 0);
        REQUIRE(hash_table.get_psl(7) == 1);
        REQUIRE(hash_table.get_psl(14) == 1);
    }
}

TEST_CASE("Find", "[find]") {
    RobinHood::RobinHoodHT<int, double, HashClass::IntIdentityHasher> hash_table(4);
    hash_table.emplace(10, 1.5);
    hash_table.emplace(20, 2.5);

    SECTION("Find returns correct value for existing key") {
        auto iter = hash_table.find(10);
        REQUIRE(iter != hash_table.end());
        REQUIRE(iter->second == 1.5);
    }

    SECTION("Find returns hash_table.end() for missing key") {
        REQUIRE(hash_table.find(99) == hash_table.end());
    }

    SECTION("Find fails to return duplicate key") {
        hash_table.emplace(20, 5.5);
        auto iter = hash_table.find(20);
        REQUIRE(iter != hash_table.end());
        REQUIRE(iter->second == 2.5);
    }
}

TEST_CASE("Rehash", "[rehash]") {
    SECTION("Rehashing only one time") {
        RobinHood::RobinHoodHT<int, int, HashClass::IntIdentityHasher> hash_table(2);
        
        for(int i = 0; i < 4 * 4; i += 4) 
            hash_table.emplace(i, i * 10);

        REQUIRE(hash_table.get_total_occupied() == 4);
        for(int i = 0; i < 4 * 4; i += 4) 
            REQUIRE(hash_table.find(i)->second == i * 10);
    }

    SECTION("Rehashing many times and stress test") {
        RobinHood::RobinHoodHT<int, int, HashClass::IntIdentityHasher> hash_table(10000);

        for(int i = 0; i < 10000 * 10000; i += 10000)
            hash_table.emplace(i, i * 2);

        REQUIRE(hash_table.get_total_occupied() == 10000);
        for(int i = 0; i < 10000 * 10000; i += 10000)
            REQUIRE(hash_table.find(i)->second == i * 2);
    }
}
