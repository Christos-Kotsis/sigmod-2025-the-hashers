#include <catch2/catch_test_macros.hpp>
#include "unchained_ht.h"

#include "myTypes.h"
#include "columnBuilder.h"
#include <nmmintrin.h>

int thread_count = 2;

uint64_t hash_func(uint32_t key) {
    return static_cast<uint64_t>(key) * 11400714819323198485ull;
}

TEST_CASE("Construct", "[Construct]") {

    SECTION("Empty build") {
        
        std::vector<std::tuple<size_t, DataType>> attrs;
        Plan plan;

        MyColumnarTable col_table(plan, 0);

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0, thread_count);
      
        REQUIRE(hash_table.adj_size == 0);
        REQUIRE(hash_table.dir_size == 2); // minimum dir-size should be 2

        UnchainedHashTable::free_tags();

    }

    SECTION("Simple creation with 1 element") {

        Plan plan;
        MyColumnarTable col_table(plan, 1);
        col_table.reserve_pages(0, 1);
        
        value_t val(14);
        col_table.set_val(0, 0, val);

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0, thread_count);
      
        REQUIRE(hash_table.adj_size == 1);
        REQUIRE(hash_table.dir_size == 2);

        UnchainedHashTable::free_tags();

    }

    SECTION("Simple creation with multiple elements") {

        Plan plan;
        MyColumnarTable col_table(plan, 1);
        col_table.reserve_pages(0, 3);        

        for (int i = 13; i < 16; i++) {
            value_t val(i);
            col_table.set_val(i - 13, 0, val);
        }

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0, thread_count);
      
        REQUIRE(hash_table.adj_size == 3);
        REQUIRE(hash_table.dir_size == 4);

        UnchainedHashTable::free_tags();        

    }

    SECTION("Creation with multiple columns and multiple elements") {

        Plan plan;
        MyColumnarTable col_table(plan, 2);
        col_table.reserve_pages(0, 3);
        col_table.reserve_pages(1, 3);   

        for (int i = 0; i < 2; i++) 
            for (int j = 13; j < 16; j++) {
                value_t val((i+1) * j);
                col_table.set_val(j - 13, i, val);
            }
        col_table.set_val(3, 1, value_t(11));
        

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 1, thread_count);
      
        REQUIRE(hash_table.adj_size == 4);
        REQUIRE(hash_table.dir_size == 8);

        UnchainedHashTable::free_tags();  

    }

    SECTION("Bloom filters check") {

        Plan plan;
        MyColumnarTable col_table(plan, 1);
        col_table.reserve_pages(0, 3);  

        uint64_t key_hash_value[3] = {0, 0, 0};
        for (int i = 0; i < 3; i++) {
            value_t val(i);
            key_hash_value[i] = hash_func(val.get_int32());
            col_table.set_val(i, 0, val);
        }      

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0, thread_count);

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
        
        Plan plan;
        MyColumnarTable col_table(plan, 1);
        col_table.reserve_pages(0, 100000);

        for (int i = 0; i < 100000; i++) {
            value_t val(i);
            col_table.set_val(i, 0, val);
        }

        UnchainedHashTable::init_tags();
        UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0, thread_count);
      
        REQUIRE(hash_table.adj_size == 100000);
        REQUIRE(hash_table.dir_size == 262144);

        UnchainedHashTable::free_tags(); 
    }

}

TEST_CASE("Lookup", "[Lookup]") {

    Plan plan;
    MyColumnarTable col_table(plan, 1);
    col_table.reserve_pages(0, 100);  

    for (int i = 0; i < 100; i++) {
        value_t val(i);
        col_table.set_val(i, 0, val);
    }

    UnchainedHashTable::init_tags();
    UnchainedHashTable::UnchainedHashTableHT hash_table(col_table, 0, thread_count);
    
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