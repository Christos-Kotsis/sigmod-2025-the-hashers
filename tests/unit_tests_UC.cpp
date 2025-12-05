#include <catch2/catch_test_macros.hpp>
#include "unchained_ht.h"

#include "myTypes.h"
#include "columnBuilder.h"
#include <nmmintrin.h>

uint64_t hash_func(uint32_t key) {
    uint64_t k = 0x8648DBDB ;
    uint32_t crc = _mm_crc32_u32(0, key);
    return crc * ((k << 32) + 1);
}

TEST_CASE("Construct", "[Construct]") {

    SECTION("Empty build") {

        MyColumnarTable col_table(0);

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0);
      
        REQUIRE(hash_table.adj_size == 0);
        REQUIRE(hash_table.dir_size == 2); // minimum dir-size should be 2

        UnchainedHashTable::free_tags();

    }

    SECTION("Simple creation with 1 element") {

        MyColumnarTable col_table(1);
        value_t val(14);
        col_table.set_at(0, 0, val);

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0);
      
        REQUIRE(hash_table.adj_size == 1);
        REQUIRE(hash_table.dir_size == 2);

        UnchainedHashTable::free_tags();

    }

    SECTION("Simple creation with multiple elements") {

        MyColumnarTable col_table(1);
        for (int i = 13; i < 16; i++) {
            value_t val(i);
            col_table.set_at(i - 13, 0, val);
        }

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0);
      
        REQUIRE(hash_table.adj_size == 3);
        REQUIRE(hash_table.dir_size == 8);

        UnchainedHashTable::free_tags();        

    }

    SECTION("Creation with multiple columns and multiple elements") {

        MyColumnarTable col_table(2);
        for (int i = 0; i < 2; i++) 
            for (int j = 13; j < 16; j++) {
                value_t val((i+1) * j);
                col_table.set_at(j - 13, i, val);
            }
        col_table.set_at(3, 1, value_t(11));
        

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 1);
      
        REQUIRE(hash_table.adj_size == 4);
        REQUIRE(hash_table.dir_size == 8);

        UnchainedHashTable::free_tags();  

    }

    SECTION("Bloom filters check") {

        MyColumnarTable col_table(1);
        uint64_t key_hash_value[3] = {0, 0, 0};
        for (int i = 0; i < 3; i++) {
            value_t val(i);
            key_hash_value[i] = hash_func(val.get_int32());
            col_table.set_at(i, 0, val);
        }      

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0);

        // Checking if the bloom filters are correct
        for (int i = 0; i < 3; i++) {
            uint64_t dir_slot = key_hash_value[i] >> hash_table.shift;
            uint64_t entry = hash_table.directory_array[dir_slot];
            uint32_t key_hash_suffix = key_hash_value[i];
            uint16_t slot = key_hash_suffix >> (32 - 11);
            uint16_t tag = UnchainedHashTable::tags[slot];
            REQUIRE(!(tag & ~(uint16_t)entry));
        }   
        
        UnchainedHashTable::free_tags();  
    }

    SECTION("Stress test") {
        
        MyColumnarTable col_table(1);
        for (int i = 0; i < 100000; i++) {
            value_t val(i);
            col_table.set_at(i, 0, val);
        }

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0);
      
        REQUIRE(hash_table.adj_size == 100000);
        REQUIRE(hash_table.dir_size == 262144);

        UnchainedHashTable::free_tags(); 
    }

}

TEST_CASE("Lookup", "[Lookup]") {

    MyColumnarTable col_table(1);
    for (int i = 0; i < 100; i++) {
        value_t val(i);
        col_table.set_at(i, 0, val);
    }

    UnchainedHashTable::init_tags();
    UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0);
    
    SECTION("Lookup on existing element") {

        UnchainedHashTable::Tuple *start, *end, *cur;
        if (hash_table.lookup(42, &start, &end)) {
            bool found = false;
            for (cur = start; cur != end; cur++) {
                if (cur->key == 42) {
                    found = true;
                    break;
                }
            }
            REQUIRE(found == true);
        } 

    }

    SECTION("Lookup on non existing element") {

        UnchainedHashTable::Tuple *start, *end, *cur;
        if (hash_table.lookup(412, &start, &end)) {
            bool found = false;
            for (cur = start; cur != end; cur++) {
                if (cur->key == 42) {
                    found = true;
                    break;
                }
            }
            REQUIRE(found == false);
        }

    }

    SECTION("Lookup on all existing elements") {

        UnchainedHashTable::Tuple *start, *end, *cur;
        for (int i = 0; i < 100; i++) {
            if (hash_table.lookup(i, &start, &end)) {
                bool found = false;
                for (cur = start; cur != end; cur++) {
                    if (cur->key == i) {
                        found = true;
                        break;
                    }
                }
                REQUIRE(found == true);
            } 
        }
        
    }
    
    UnchainedHashTable::free_tags(); 

}

