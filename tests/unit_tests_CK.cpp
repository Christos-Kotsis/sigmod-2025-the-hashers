#include <catch2/catch_test_macros.hpp>
#include "cuckoo.h"

TEST_CASE("Emplace", "[emplace]") {
    Cuckoo::CuckooHT<int, int> hash_table_int(10);
    Cuckoo::CuckooHT<double, double> hash_table_float(10);
    Cuckoo::CuckooHT<const char*, const char*> hash_table_string(10);

    SECTION("Simple insertion") {
        REQUIRE(hash_table_int.emplace(1, 100) == true);
        REQUIRE(hash_table_int.get_total_occupied() == 1);

        REQUIRE(hash_table_float.emplace(1.1, 10.30) == true);
        REQUIRE(hash_table_float.get_total_occupied() == 1);
        
        REQUIRE(hash_table_string.emplace("string", "example") == true);
        REQUIRE(hash_table_string.get_total_occupied() == 1);
    }

    SECTION("Inserting multiple unique keys") {
        REQUIRE(hash_table_int.emplace(1, 100) == true);
        REQUIRE(hash_table_int.emplace(2, 200) == true);
        REQUIRE(hash_table_int.emplace(3, 300) == true);
        REQUIRE(hash_table_int.get_total_occupied() == 3);

        REQUIRE(hash_table_float.emplace(1.1, 10.30) == true);
        REQUIRE(hash_table_float.emplace(2.2, 20.30) == true);
        REQUIRE(hash_table_float.emplace(3.3, 30.30) == true);
        REQUIRE(hash_table_float.get_total_occupied() == 3);

        REQUIRE(hash_table_string.emplace("string1", "example1") == true);
        REQUIRE(hash_table_string.emplace("string2", "example2") == true);
        REQUIRE(hash_table_string.emplace("string3", "example3") == true);
        REQUIRE(hash_table_string.get_total_occupied() == 3);
    }

    SECTION("Inserting duplicate key") {
        REQUIRE(hash_table_int.emplace(1, 111) == true);
        REQUIRE(hash_table_int.emplace(1, 222) == false);
        REQUIRE(hash_table_int.get_total_occupied() == 1);
    }

    SECTION("Inserting causes kickout without rehasing") {
        Cuckoo::CuckooHT<int, int> small_hash_table(4);
        REQUIRE(small_hash_table.emplace(1, 10) == true);
        REQUIRE(small_hash_table.get_total_occupied() == 1);

        REQUIRE(small_hash_table.emplace(5, 30) == true);
        REQUIRE(small_hash_table.get_total_occupied() == 2);

        REQUIRE(small_hash_table.emplace(4, 40) == true);
        REQUIRE(small_hash_table.get_total_occupied() == 3);
    }
}

TEST_CASE("Find", "[find]") {
    Cuckoo::CuckooHT<int, const char*> hash_table(10);
    hash_table.emplace(10, "ten");
    hash_table.emplace(20, "twenty");

    SECTION("Find returns correct value for existing key") {
        auto result = hash_table.find(10);
        REQUIRE(result != hash_table.end());
        REQUIRE(result->second == "ten");
    }

    SECTION("Find returns hash_table.end() for missing key") {
        auto result = hash_table.find(99);
        REQUIRE(result == hash_table.end());
    }

    SECTION("Find fails to return duplicate key") {
        hash_table.emplace(10, "TEN");
        auto result = hash_table.find(10);
        REQUIRE(result != hash_table.end());
        REQUIRE(result->second == "ten");
    }

    SECTION("Find searches on the second array") {
        Cuckoo::CuckooHT<int, int> small_hash_table(4);
        small_hash_table.emplace(1, 10);
        small_hash_table.emplace(5, 30);
        small_hash_table.emplace(4, 40);

        auto res1 = small_hash_table.find(1);
        auto res2 = small_hash_table.find(5);
        auto res3 = small_hash_table.find(4);
        REQUIRE(res1 != small_hash_table.end());
        REQUIRE(res1->second == 10);
        REQUIRE(res2 != small_hash_table.end());
        REQUIRE(res2->second == 30);
        REQUIRE(res3 != small_hash_table.end());
        REQUIRE(res3->second == 40);
    }
}

TEST_CASE("Rehash", "[rehash]") {
    
    SECTION("Rehashing only one time") {
        Cuckoo::CuckooHT<int, int> hash_table(4);
        for(int i = 0; i < 4*4; i+=4) 
            REQUIRE(hash_table.emplace(i, i * 10) == true);
        
        REQUIRE(hash_table.get_total_occupied() == 4);
        for(int i = 0; i < 4*4; i+=4) 
            REQUIRE(hash_table.find(i)->second == i * 10);
    }

    SECTION("Rehashing many times and stress test") {
        Cuckoo::CuckooHT<int, int> hash_table(10000);
        for(int i = 0; i < 10000 * 10000; i += 10000) 
            REQUIRE(hash_table.emplace(i, i + 10) == true);
        
        REQUIRE(hash_table.get_total_occupied() == 10000);
        for(int i = 0; i < 10000 * 10000; i += 10000) 
            REQUIRE(hash_table.find(i)->second == i + 10);
    }
}
