#include "myTypes.h"
#include <cstdint>
#include <hardware.h>
#include <plan.h>
#include <table.h>
#include <inner_column.h>
#include "columnBuilder.h"

#include <zlib.h> 

namespace UnchainedHashTable {

inline uint16_t* tags = nullptr; // Precalculated 4 bit Bloom filter tags
inline void init_tags(void) {
    tags = new uint16_t[1 << 11]();
    // precalculate the tags array 
    // initialize the first 1820 entries
    int set = (1 << 4) - 1;
    int limit = (1 << 16);
    int i = 0;
    int c, r;
    while (set < limit) {
        tags[i] = set;
        c = set & - set;
        r = set + c;
        set = (((r ^ set) >> 2) / c) | r;
        i++;
    }

    // initialize randomly the remaining entries
    srand(time(nullptr));
    for (; i < 2048; i++) {
        tags[i] = tags[rand() % 1820];
    }
}

inline void free_tags(void) {
    delete[] tags;
}

struct Tuple { 
    uint32_t key;
    size_t record;
};

struct UnchainedHashTableHT {
    uint64_t* directory_base;   // the directory with pointers to the array of tuples
    uint64_t* directory_array;  // pointer into directory_base (directory_array = directory_base + 1)
                                // directory_array[-1] is now valid 
    Tuple* adjacency_array;     // the array of tuples  

    uint8_t shift; 
    size_t dir_size;
    size_t adj_size;

    UnchainedHashTableHT(MyColumnarTable& table, size_t join_column) {
        uint16_t tag;
        uint32_t key; 
        uint64_t hash, slot;
        value_t val_key;
        Tuple* target;
        size_t num_tuples = table.num_rows;
    
        // compute the smallest power-of-two directory size (>= num_tuples * 2)
        // and adjust 'shift' accordingly as the size grows
        size_t min_dir_size = num_tuples * 2;
        dir_size = 2;
        shift = 63;
        while (dir_size < min_dir_size) { 
            dir_size <<= 1;
            shift--; 
        }

        directory_base = new uint64_t[dir_size + 1]();
        directory_array = directory_base + 1; // in order to be able to use: directory_array[-1] 

        // first pass -- set up the bloom filters and counters
        size_t null_counter = 0;
        for (size_t i = 0; i < num_tuples; i++) {
            val_key = table.get_at(i, join_column);
            if (val_key.is_none()) {
                null_counter++;
                continue;
            }
            key = val_key.get_int32();
            hash = hash_func(key);
            slot = hash >> shift;
            directory_array[slot] += (sizeof(Tuple) << 16); 
            tag = computeTag(hash);
            directory_array[slot] |= tag; // build the bloom filter
        }

        // initialize the directory entries with the actual pointers 
        // based on the previously computed counters
        adj_size = num_tuples - null_counter;
        adjacency_array = new Tuple[adj_size](); 
        uint64_t cur = (uint64_t)adjacency_array;
        directory_array[-1] = cur << 16;
        uint64_t tmp;
        for (size_t i = 0; i < dir_size; i++) {
            tmp = directory_array[i] >> 16; // size of range[i] (bytes)
            directory_array[i] = (cur << 16) | ((uint16_t)directory_array[i]);
            cur += tmp;
        }

        // second pass -- fill the adjacency array 
        for (size_t i = 0; i < num_tuples; i++) {
            val_key = table.get_at(i, join_column);
            if (val_key.is_none()) {
                null_counter++;
                continue;
            }
            key = val_key.get_int32();
            hash = hash_func(key);
            slot = hash >> shift;
            target = (Tuple*)(directory_array[slot] >> 16);
            target->key = key;
            target->record = i;
            directory_array[slot] += (sizeof(Tuple) << 16);
        }
    }

    ~UnchainedHashTableHT() {
        delete[] adjacency_array;
        delete[] directory_base;
    }

    // false -> it’s definitely not included
    // true -> search the tuples from start to end because it might be included (or might not)
    bool lookup(uint32_t key, Tuple** start, Tuple** end) {
        uint64_t hash = hash_func(key);
        uint64_t slot = hash >> shift;
        uint64_t entry = directory_array[slot];
        if (!couldContain(entry, hash))
            return false;
        *start = (Tuple*)(directory_array[slot - 1] >> 16);
        *end = (Tuple*)(entry >> 16);
        return true;
    }

    bool couldContain(uint16_t entry_filter, uint32_t hash_suffix) {
        uint16_t slot = hash_suffix >> (32 - 11);
        uint16_t tag = tags[slot];
        return !(tag & ~entry_filter);
    }

    uint64_t hash_func(uint32_t key) {
        uint64_t k = 0x8648DBDB ;
        uint32_t crc = crc32(0, reinterpret_cast<const Bytef*>(&key), sizeof(key));
        return crc * ((k << 32) + 1);
    }

    uint16_t computeTag(uint32_t hash_suffix) {
        uint16_t slot = hash_suffix >> (32 - 11);
        return tags[slot];
    }
};

// Gospers Hack https://programmingforinsomniacs.blogspot.com/2018/03/gospers-hack-explained.html
// used in init_tags 
}