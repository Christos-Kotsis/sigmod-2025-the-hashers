#pragma once
#include "myTypes.h"
#include <cstdint>
#include <hardware.h>
#include <plan.h>
#include <table.h>
#include <inner_column.h>
#include "columnBuilder.h"
#include <nmmintrin.h>
#include <cmath>
#include <omp.h>

namespace UnchainedHashTable {

inline uint16_t* tags = 0; // Precalculated 4 bit Bloom filter tags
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
    srand(1);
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

#define LARGE_CHUNK_SIZE 1 * 1024 * 1024 
#define SMALL_CHUNK_SIZE 8 * 1024

struct level1_info {    
    char* my_chunk;

    level1_info(char* my_chunk) 
    : my_chunk(my_chunk) 
    {}

    char* allocate_large_chunk() {
        char *ret = my_chunk;
        my_chunk += LARGE_CHUNK_SIZE;
        return ret;
    }
};

struct level2_info {
    size_t free_space;
    char* my_chunk;

    level2_info()
    : my_chunk(0), free_space(0)
    {} 

    void addSpace(char* new_chunk) {
        this->my_chunk = new_chunk;
        this->free_space = LARGE_CHUNK_SIZE;
    }

    size_t freeSpace() const {
        return free_space;
    }

    char* allocate_small_chunk() {
        char *ret = my_chunk;
        free_space -= SMALL_CHUNK_SIZE; 
        my_chunk += SMALL_CHUNK_SIZE;
        return ret;
    }
};

struct level3_info_node {
    char* my_chunk;
    struct level3_info_node* next_node;

    level3_info_node()
    : my_chunk(0), next_node(0)
    {}
};  

struct level3_info {
    size_t last_node_free_space;
    struct level3_info_node* list_head;
    struct level3_info_node* list_tail;

    level3_info() 
    : list_head(0), list_tail(0), last_node_free_space(0)
    {}
    
    size_t freeSpace() const {
        return last_node_free_space;
    }

    void addSpace(char* new_chunk) {
        last_node_free_space = SMALL_CHUNK_SIZE;
        level3_info_node* new_node = new level3_info_node();
        if (list_tail == 0) {    
            list_head = list_tail = new_node;
        } else {
            list_tail->next_node = new_node;
            list_tail = new_node;
        }
        list_tail->my_chunk = new_chunk;
    }

    char* allocate_tuple() {
        char* ret = list_tail->my_chunk + SMALL_CHUNK_SIZE - last_node_free_space;
        last_node_free_space -= sizeof(Tuple);
        return ret;
    }
 
    ~level3_info() {
        struct level3_info_node* tmp_node;
        while (list_head) {
            tmp_node = list_head->next_node;
            delete list_head;
            list_head = tmp_node;
        }
    }
};

struct UnchainedHashTableHT {
    uint64_t* directory_base;   // the directory with pointers to the array of tuples
    uint64_t* directory_array;  // pointer into directory_base (directory_array = directory_base + 1)
                                // directory_array[-1] is now valid 
    Tuple* adjacency_array;     // the array of tuples  

    uint8_t shift; 
    size_t dir_size;
    size_t adj_size;

    uint64_t hash_func(uint32_t key) {
        return static_cast<uint64_t>(key) * 11400714819323198485ull;
    }

    void consume(Tuple p, level1_info& level1, level2_info& level2, 
            level3_info* level3, size_t* counts, size_t numPartitions) {
        uint64_t tmp = std::log2(numPartitions), part;
        part = (tmp) ? (hash_func(p.key) >> (64 - tmp)) : 0;
        if (level3[part].freeSpace() < sizeof(Tuple)) {
            if (level2.freeSpace() < SMALL_CHUNK_SIZE) 
                level2.addSpace(level1.allocate_large_chunk());
            level3[part].addSpace(level2.allocate_small_chunk());
        }

        *(Tuple*)(level3[part].allocate_tuple()) = p;
        counts[part]++;
    }

    UnchainedHashTableHT(MyColumnarTable& table, size_t join_column)  {
        int numPartitions = 4;
        size_t num_tuples = table.num_rows;
    
        // compute the smallest power-of-two directory size (>= num_tuples * 2)
        // and adjust 'shift' accordingly as the size grows
        size_t min_dir_size = num_tuples;
        dir_size = 2;
        shift = 63;
        while (dir_size < min_dir_size || dir_size < numPartitions) { 
            dir_size <<= 1;
            shift--; 
        }

        directory_base = new uint64_t[dir_size + 1]();
        directory_array = directory_base + 1; // in order to be able to use: directory_array[-1] 

        char** mems_store = new char*[numPartitions]();
        size_t** count_store = new size_t*[numPartitions]();
        level3_info** l3_array = new level3_info*[numPartitions](); 
        level3_info* partition_info = new level3_info[numPartitions](); 

        std::vector<std::thread> threads;
        int num_threads = numPartitions;
        size_t chunk_size = (num_tuples + num_threads - 1) / num_threads;
        for (size_t t = 0; t < num_threads; t++) {
            threads.emplace_back([&, t]() {
                char* my_mem = new char[num_tuples * sizeof(Tuple) + numPartitions * SMALL_CHUNK_SIZE]();
        
                level1_info l1(my_mem);
                level2_info l2;
                level3_info* l3 = new level3_info[numPartitions]();
                size_t* counts = new size_t[numPartitions]();

                size_t start = t * chunk_size;
                size_t end = std::min(start + chunk_size, num_tuples);
                for (size_t i = start; i < end; i++) {
                    Tuple p;
                    value_t val_key = table.get_val(i, join_column);
                    if (val_key.is_none())
                        continue;
                    consume({val_key.get_int32(), i+1}, l1, l2, l3, counts, numPartitions);
                }

                mems_store[t] = my_mem;
                count_store[t] = counts;
                l3_array[t] = l3;

            });
        }

        for (auto& th : threads)
            th.join();

        uint64_t* counts_per_partitions = new uint64_t[numPartitions]();
        uint64_t* prevCount = new uint64_t[numPartitions]();
        uint64_t total_count = 0;

        for (int i = 0; i < numPartitions; i++) { // partitions
            for (int j = 0; j < numPartitions; j++) { //threads
                counts_per_partitions[i] += count_store[j][i];
                level3_info& source = l3_array[j][i]; 

                if (source.list_head == 0) 
                    continue;

                if (partition_info[i].list_tail == 0) {
                    partition_info[i].list_head = source.list_head;
                    partition_info[i].list_tail = source.list_tail;
                } else {
                    partition_info[i].list_tail->next_node = source.list_head;
                    partition_info[i].list_tail = source.list_tail;
                }

                source.list_head = 0;
                source.list_tail = 0;
            }
            total_count += counts_per_partitions[i];
            if (i) 
                prevCount[i] = prevCount[i-1] + counts_per_partitions[i-1];
        }
    
        adj_size = (size_t)total_count;
        adjacency_array = new Tuple[adj_size](); 
        directory_array[-1] = (uint64_t(adjacency_array)) << 16;

        threads.clear();
        for (int t = 0; t < num_threads; t++) {
            threads.emplace_back([&, t]() {
                    int partition = t;
                    level3_info& my_info = partition_info[partition];
                    
                    for (level3_info_node* current_node = my_info.list_head; current_node;
                        current_node = current_node->next_node) {
                            
                        Tuple* arr = (Tuple*)current_node->my_chunk;
                        for (size_t i = 0; i < SMALL_CHUNK_SIZE / sizeof(Tuple); i++) {
                            if (!arr[i].record)
                                break;

                            uint32_t key = arr[i].key;
                            uint64_t hash = hash_func(key);
                            uint64_t slot = hash >> shift;

                            directory_array[slot] += (sizeof(Tuple) << 16); 
                            uint16_t tag = computeTag(hash);
                            directory_array[slot] |= tag; // build the bloom filter
                        }
                    }

                    uint64_t k = 64 - shift;
                    uint64_t start = (partition << k) / numPartitions;
                    uint64_t end = ((partition + 1) << k) / numPartitions;
            
                    uint64_t my_prev_count = prevCount[partition];
                    uint64_t cur = (uint64_t)(&adjacency_array[my_prev_count]);

                    for (uint64_t i = start; i < end; ++i) {
                        uint64_t val = directory_array[i] >> 16;
                        directory_array[i] = (cur << 16) | ((uint16_t)directory_array[i]);
                        cur += val;
                    }

                    for (level3_info_node* current_node = my_info.list_head; current_node;
                        current_node = current_node->next_node) {
                        
                        Tuple* arr = (Tuple*)current_node->my_chunk;
                        for (size_t i = 0; i < SMALL_CHUNK_SIZE / sizeof(Tuple); i++) {
                            if (!arr[i].record)
                                break;

                            uint32_t key = arr[i].key;
                            uint64_t hash = hash_func(key);
                            uint64_t slot = hash >> shift;
                            
                            Tuple* target = (Tuple*)(directory_array[slot] >> 16);
                            target->key = key;                 
                            target->record = arr[i].record;
                            directory_array[slot] += (sizeof(Tuple) << 16);
                        }
                    }
                });
        }

        for (auto& th : threads)
            th.join();

        for (int i = 0; i < numPartitions; i++) {
            delete[] mems_store[i];
            delete[] count_store[i];
            
            for (int j = 0; j < numPartitions; j++) {
                level3_info_node *tmp = l3_array[j][i].list_head, *tmp1;
                while (tmp) {
                    tmp1 = tmp->next_node;
                    delete tmp;
                    tmp = tmp1;
                }
            }
        }

        for (int i = 0; i < numPartitions; i++)
            delete[] l3_array[i];

        delete[] mems_store;
        delete[] count_store;
        delete[] counts_per_partitions;
        delete[] prevCount;
        delete[] l3_array;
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

    uint16_t computeTag(uint32_t hash_suffix) {
        uint16_t slot = hash_suffix >> (32 - 11);
        return tags[slot];
    }
};

// Gospers Hack https://programmingforinsomniacs.blogspot.com/2018/03/gospers-hack-explained.html
// used in init_tags 
}