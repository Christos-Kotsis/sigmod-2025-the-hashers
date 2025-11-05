#include <catch2/catch_test_macros.hpp>
#include "hopschotch.h"
#include "hash_class.h"

TEST_CASE("Emplace", "[emplace]") {
    Hopschotch::HopschotchHT<int, int, HashClass::IntIdentityHasher> hash_table_int(4);
    Hopschotch::HopschotchHT<double, double> hash_table_double(4);
    Hopschotch::HopschotchHT<int, const char*, HashClass::IntIdentityHasher> hash_table_string(4);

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
        Hopschotch::HopschotchHT<int, int, HashClass::IntIdentityHasher> hash_table(5);
        int size = hash_table.get_array_size();
        for (int i = 0; i < 5; i++) 
            hash_table.emplace(i*size, i + 100);            
        REQUIRE(hash_table.get_total_occupied() == 5);
    }

    SECTION("One key per neighborhood") {
        Hopschotch::HopschotchHT<int, int, HashClass::IntIdentityHasher> hash_table(32); 
        for (int i = 0; i < 32; i ++)
            hash_table.emplace(i, i);
        REQUIRE(hash_table.get_total_occupied() == 32);

        for (int i = 0; i < 32; i++) 
            REQUIRE(hash_table.get_bitmap_at(i) == 0x8000);    
        for (int i = 32; i < hash_table.get_array_size(); i++)
            REQUIRE(hash_table.get_bitmap_at(i) == 0);    
    }

    SECTION("Full neighborhood") {
        Hopschotch::HopschotchHT<int, int, HashClass::IntIdentityHasher> hash_table(32); 
        for (int i = 0; i < hash_table.get_array_size() * 16; i += hash_table.get_array_size())
            hash_table.emplace(i, i);

        REQUIRE(hash_table.get_bitmap_at(0) == 0xffff);

        for (int i = 1; i < hash_table.get_array_size(); i++) 
            REQUIRE(hash_table.get_bitmap_at(i) == 0);
    }

    SECTION("Empty not found in neighborhood"){
        Hopschotch::HopschotchHT<int, int, HashClass::IntIdentityHasher> hash_table(32); 

        // first 32 buckets -> bitmap = 0x80
        for (int i = 0; i <= 32; i ++)
            hash_table.emplace(i, i);

        // hash_bucket = 0, empty found in 33, shift to create an empty bucket at [0,7]
        hash_table.emplace(2 * (int)hash_table.get_array_size(), 10);
    
        // first look at neighborhood [18,33], swap 18 <-> 33 and array[18].bitmap = 0x0001 
        REQUIRE(hash_table.get_bitmap_at(18) == 0x0001);

        // array[18] is empty, shift again 
        // look at neighborhood [3,18], swap 3 <-> 18 and array[3].bitmap = 0x0001
        REQUIRE(hash_table.get_bitmap_at(3) == 0x0001);

        // empty at 3 , array[0].bitmap = 0x9000
        REQUIRE(hash_table.get_bitmap_at(0) == 0x9000);

        // hash_bucket = 0, empty found in 34, shift to create an empty bucket at [0,7]
        hash_table.emplace(3 * (int)hash_table.get_array_size(), 10);
    
        // first look at neighborhood [19,34], swap 19 <-> 34 and array[19].bitmap = 0x0001 
        REQUIRE(hash_table.get_bitmap_at(19) == 0x0001);

        // array[19] is empty, shift again 
        // look at neighborhood [4,19], swap 4 <-> 19 and array[4].bitmap = 0x0001
        REQUIRE(hash_table.get_bitmap_at(4) == 0x0001);

        // empty at 4 , array[0].bitmap = 0x9800
        REQUIRE(hash_table.get_bitmap_at(0) == 0x9800);
    }

    SECTION("Wrap-around") {
        Hopschotch::HopschotchHT<int, int, HashClass::IntIdentityHasher> hash_table(32);

        int sz = hash_table.get_array_size();
        for (int i = 0; i < 15; i++)
            hash_table.emplace(sz*i + sz - 1, 1);

        REQUIRE(hash_table.get_total_occupied() == 15);
        REQUIRE(hash_table.get_bitmap_at(sz-1) == 0xfffe);
    }
}

TEST_CASE("Find", "[find]") {
    Hopschotch::HopschotchHT<int, double, HashClass::IntIdentityHasher> hash_table(4);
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
        Hopschotch::HopschotchHT<int, int, HashClass::IntIdentityHasher> hash_table(32);
        
        int sz = hash_table.get_array_size();
        for (int i = 0; i < sz * 16; i += hash_table.get_array_size())
            hash_table.emplace(i, i);
        REQUIRE(hash_table.get_bitmap_at(0) == 0xffff);

        sz = hash_table.get_array_size();
        hash_table.emplace((int)sz * 16, 0);
        int sz_after_rehash = hash_table.get_array_size();

        REQUIRE(sz_after_rehash == 2 * sz);
    }

    SECTION("Rehashing many times and stress test") {
        Hopschotch::HopschotchHT<int, int, HashClass::IntIdentityHasher> hash_table(10000);

        for(int i = 0; i < 10000 * 10000; i += 10000)
            hash_table.emplace(i, i * 2);
        
        REQUIRE(hash_table.get_total_occupied() == 10000);
        for(int i = 0; i < 10000 * 10000; i += 10000)
            REQUIRE(hash_table.find(i)->second == i * 2);
    }
}
