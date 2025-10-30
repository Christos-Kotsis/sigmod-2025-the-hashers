#include <catch2/catch_test_macros.hpp>
#include "hopschotch.h"

TEST_CASE("Emplace", "[emplace]") {
    Hopschotch::HopschotchHT<int, int> hash_table_int(4);
    Hopschotch::HopschotchHT<double, double> hash_table_double(4);
    Hopschotch::HopschotchHT<int, const char*> hash_table_string(4);

    SECTION("Simple insertions") {
        REQUIRE(hash_table_int.emplace(1, 10) == true);
        REQUIRE(hash_table_int.get_total_occupied() == 1);

        REQUIRE(hash_table_double.emplace(1.3, 3.4) == true);
        REQUIRE(hash_table_double.get_total_occupied() == 1);
        
        REQUIRE(hash_table_string.emplace(1, "Hello") == true);
        REQUIRE(hash_table_string.get_total_occupied() == 1);
    }

    SECTION("Inserting multiple unique keys") {
        REQUIRE(hash_table_int.emplace(1, 100) == true);
        REQUIRE(hash_table_int.emplace(2, 200) == true);
        REQUIRE(hash_table_int.emplace(3, 300) == true);
        REQUIRE(hash_table_int.get_total_occupied() == 3);

        REQUIRE(hash_table_double.emplace(1.1, 10.30) == true);
        REQUIRE(hash_table_double.emplace(2.2, 20.30) == true);
        REQUIRE(hash_table_double.emplace(3.3, 30.30) == true);
        REQUIRE(hash_table_double.get_total_occupied() == 3);

        REQUIRE(hash_table_string.emplace(1, "example1") == true);
        REQUIRE(hash_table_string.emplace(2, "example2") == true);
        REQUIRE(hash_table_string.emplace(3, "example3") == true);
        REQUIRE(hash_table_string.get_total_occupied() == 3);
    }

    SECTION("Inserting duplicate key") {
        REQUIRE(hash_table_int.emplace(1, 111) == true);
        REQUIRE(hash_table_int.emplace(1, 222) == false);
        REQUIRE(hash_table_int.get_total_occupied() == 1);
    }

    SECTION("Same hash") {
        Hopschotch::HopschotchHT<int, int> hash_table(5);
        int size = hash_table.get_array_size();
        for (int i = 0; i < 5; i++) 
            REQUIRE(hash_table.emplace(i*size, i + 100) == true);            
    }

    SECTION("One key per neighborhood") {
        Hopschotch::HopschotchHT<int, int> hash_table(16); 
        for (int i = 0; i < 16; i ++)
            REQUIRE(hash_table.emplace(i, i) == true);

        for (int i = 0; i < 16; i++) 
            REQUIRE(hash_table.get_bitmap_at(i) == 0x80);    
        for (int i = 16; i < hash_table.get_array_size(); i++)
            REQUIRE(hash_table.get_bitmap_at(i) == 0);    
    }

    SECTION("Full neighborhood") {
        Hopschotch::HopschotchHT<int, int> hash_table(16); 
        for (int i = 0; i < hash_table.get_array_size() * 8; i += hash_table.get_array_size())
            REQUIRE(hash_table.emplace(i, i) == true);

        REQUIRE(hash_table.get_bitmap_at(0) == 0xff);

        for (int i = 1; i < hash_table.get_array_size(); i++) 
            REQUIRE(hash_table.get_bitmap_at(i) == 0);
    }

    SECTION("Empty not found in neighborhood"){
        Hopschotch::HopschotchHT<int, int> hash_table(16); 

        // first 16 buckets -> bitmap = 0x80
        for (int i = 0; i <= 16; i ++)
            REQUIRE(hash_table.emplace(i, i) == true);

        // hash_bucket = 0, empty found in 17, shift to create an empty bucket at [0,7]
        REQUIRE(hash_table.emplace(2 * (int)hash_table.get_array_size(), 10) == true);
    
        // first look at neighborhood [10,17], swap 10 <-> 17 and bitmap[10] = 0x01 
        REQUIRE(hash_table.get_bitmap_at(10) == 0x01);

        // array[10] is empty, shift again 
        // look at neighborhood [3,10], swap 3 <-> 10 and array[3].bitmap = 0x01
        REQUIRE(hash_table.get_bitmap_at(3) == 0x01);

        // empty at 3 , array[0].bitmap = 0x90
        REQUIRE(hash_table.get_bitmap_at(0) == 0x90);

        // hash_bucket = 0, empty found in 18, shift to create an empty bucket at [0,7]
        REQUIRE(hash_table.emplace(3 * (int)hash_table.get_array_size(), 10) == true);
    
        // first look at neighborhood [11,18], swap 11 <-> 18 and bitmap[11] = 0x01 
        REQUIRE(hash_table.get_bitmap_at(11) == 0x01);

        // array[11] is empty, shift again 
        // look at neighborhood [4,11], swap 4 <-> 11 and array[4].bitmap = 0x01
        REQUIRE(hash_table.get_bitmap_at(4) == 0x01);

        // empty at 4 , array[0].bitmap = 0x98
        REQUIRE(hash_table.get_bitmap_at(0) == 0x98);
    }

    SECTION("Wrap-around") {
        Hopschotch::HopschotchHT<int, int> hash_table(16);

        int sz = hash_table.get_array_size();
        for (int i = 0; i < 7; i++)
            REQUIRE(hash_table.emplace(sz*i + sz - 1, 1) == true);
        
        REQUIRE(hash_table.get_bitmap_at(sz-1) == 0xfe);
    }
}

TEST_CASE("Find", "[find]") {
    Hopschotch::HopschotchHT<int, double> hash_table(4);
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

    SECTION("Full neighborhood rehash") {
        Hopschotch::HopschotchHT<int, int> hash_table(16); 
        for (int i = 0; i < hash_table.get_array_size() * 8; i += hash_table.get_array_size())
            REQUIRE(hash_table.emplace(i, i) == true);

        REQUIRE(hash_table.get_bitmap_at(0) == 0xff);

        int sz = hash_table.get_array_size();
        REQUIRE(hash_table.emplace((int)sz * 8, 0) == true);
        int sz_after_rehash = hash_table.get_array_size();

        REQUIRE(sz_after_rehash == 2 * sz);
    }

    SECTION("Rehashing many times and stress test") {
        Hopschotch::HopschotchHT<int, int> hash_table(10000);

        for(int i = 0; i < 10000 * 10000; i += 10000)
            REQUIRE(hash_table.emplace(i, i * 2) == true);

        REQUIRE(hash_table.get_total_occupied() == 10000);
        for(int i = 0; i < 10000 * 10000; i += 10000)
            REQUIRE(hash_table.find(i)->second == i * 2);
    }
}
