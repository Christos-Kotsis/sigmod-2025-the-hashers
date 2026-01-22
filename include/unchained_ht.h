#include "myTypes.h"
#include <cstdint>
#include <hardware.h>
#include <plan.h>
#include <table.h>
#include <inner_column.h>
#include "columnBuilder.h"
#include <nmmintrin.h>
#include <omp.h>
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

#define LARGE_CHUNK_SIZE 16 * 512 * 1024
#define SMALL_CHUNK_SIZE 512 * 1024

struct alignas(64) l2_allocator {
    char* mem = nullptr;
    size_t offset = LARGE_CHUNK_SIZE;

    size_t free_space() {
        return LARGE_CHUNK_SIZE - offset;
    }

    char* allocate(size_t bytes) {
        char* ret = mem + offset;
        offset += bytes;
        return ret;
    }

    void add_space(char* newmem) {
        mem = newmem;
        offset = 0;
    }
};

struct chunk {
    char* mem;
    size_t offset;
    chunk* next;
};

struct alignas(64) l3_allocator {
    chunk* list_head = nullptr;
    chunk* list_tail = nullptr;
    size_t tail_offset = SMALL_CHUNK_SIZE;

    size_t free_space() {
        return SMALL_CHUNK_SIZE - tail_offset;
    }

    char* allocate_tuple() {
        char* ret = list_tail->mem + list_tail->offset;
        list_tail->offset += sizeof(Tuple);
        tail_offset = list_tail->offset;
        return ret;
    }

    void add_space(chunk* new_chunk, char* data_mem) {
        if (list_tail != nullptr) {
            list_tail->next = new_chunk;
            list_tail = new_chunk;
        } else {
            list_head = list_tail = new_chunk;
        }

        new_chunk->mem = data_mem;
        new_chunk->offset = 0;
        new_chunk->next = nullptr;
        tail_offset = 0;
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

    UnchainedHashTableHT(MyColumnarTable& table, size_t join_column, int num_partitions) {
        size_t num_tuples = table.num_rows;
        int num_threads = num_partitions;
    
        // compute the smallest power-of-two directory size (>= num_tuples * 2)
        // and adjust 'shift' accordingly as the size grows
        size_t min_dir_size = num_tuples * 1.5;
        dir_size = 2;
        shift = 63;
        while (dir_size < min_dir_size || dir_size < num_partitions) { 
            dir_size <<= 1;
            shift--; 
        }

        int log_num_partitions = 0;
        int n = 1;
        while (n != num_partitions) {
            log_num_partitions += 1;
            n <<= 1;
        }

        directory_base = new uint64_t[dir_size + 1]();
        directory_array = directory_base + 1; // in order to be able to use: directory_array[-1] 
        
        l2_allocator* threads_level2 = new l2_allocator[num_threads]; 
        l3_allocator** threads_level3 = new l3_allocator*[num_threads];
        size_t** threads_counts = new size_t*[num_threads];        

        for (int i = 0; i < num_threads; i++) {
            threads_level3[i] = new l3_allocator[num_partitions]();
            threads_counts[i] = new size_t[num_partitions]();
        }

        size_t* offsets = new size_t[num_partitions];
        #pragma omp parallel num_threads(num_threads)
        {
            int tid = omp_get_thread_num();
            uint64_t my_partition = tid;
 
            l2_allocator& level2 = threads_level2[tid];
            l3_allocator* level3 = threads_level3[tid];
            size_t* counts = threads_counts[tid];

            if (table.columns[join_column].is_idx) {
                #pragma omp for schedule(static) 
                for (int i = 0; i < num_tuples; i++) {
                    uint32_t key = table.get_val_idx(i, join_column);
                    uint64_t part = (log_num_partitions > 0) ? (hash_func(key) >> (64 - log_num_partitions)) : 0;
                    if (level3[part].free_space() < sizeof(Tuple)) {
                        if (level2.free_space() < sizeof(chunk) + SMALL_CHUNK_SIZE) {
                            level2.add_space((char*)malloc(LARGE_CHUNK_SIZE)); 
                        }
                        chunk* new_chunk = (chunk*)level2.allocate(sizeof(chunk));
                        char* data = level2.allocate(SMALL_CHUNK_SIZE);
                        level3[part].add_space(new_chunk, data);
                    }

                    Tuple* target = (Tuple*)level3[part].allocate_tuple();
                    target->key = key;
                    target->record = i;
                    counts[part]++;
                }
            } else {
                #pragma omp for schedule(static) 
                for (int i = 0; i < num_tuples; i++) {
                    value_t val_key = table.get_val_colt(i, join_column);
                    if (val_key.is_none())
                        continue;
                    
                    uint32_t key = val_key.get_int32();

                    uint64_t part = (log_num_partitions > 0) ? (hash_func(key) >> (64 - log_num_partitions)) : 0;
                    if (level3[part].free_space() < sizeof(Tuple)) {
                        if (level2.free_space() < sizeof(chunk) + SMALL_CHUNK_SIZE) {
                            level2.add_space((char*)malloc(LARGE_CHUNK_SIZE)); 
                        }
                        chunk* new_chunk = (chunk*)level2.allocate(sizeof(chunk));
                        char* data = level2.allocate(SMALL_CHUNK_SIZE);
                        level3[part].add_space(new_chunk, data);
                    }

                    Tuple* target = (Tuple*)level3[part].allocate_tuple();
                    target->key = key;
                    target->record = i;
                    counts[part]++;
                }
            }
        
            #pragma omp single 
            {
                size_t current_total = 0;
                for (int p = 0; p < num_partitions; p++) {
                    size_t partition_size = 0;
                    for (int t = 0; t < num_threads; t++) 
                        partition_size += threads_counts[t][p];
                    offsets[p] = current_total; 
                    current_total += partition_size;
                }

                adj_size = current_total;
                adjacency_array = new Tuple[adj_size]; 
                uint64_t cur = (uint64_t)adjacency_array;
                directory_array[-1] = cur << 16;
            }

            struct chunk* my_list_head = nullptr;
            struct chunk* my_list_tail = nullptr;

            for (int t = 0; t < num_threads; t++) {
                struct chunk* t_head = threads_level3[t][my_partition].list_head; 
                struct chunk* t_tail = threads_level3[t][my_partition].list_tail;

                if (t_head != nullptr) {
                    if (my_list_head != nullptr) {
                        my_list_tail->next = t_head;
                        my_list_tail = t_tail;
                    } else {
                        my_list_head = t_head;
                        my_list_tail = t_tail;
                    }
                }
            }
    
            uint64_t prev_count = offsets[my_partition];

            struct chunk* current = my_list_head;      
            while (current) {
                size_t i = 0;
                size_t my_offset = 0;
                Tuple* mem = (Tuple*)current->mem;

                while (my_offset != current->offset) {
                    my_offset += sizeof(Tuple);
                    Tuple p = mem[i++];
                    
                    uint32_t key = p.key;
                    uint64_t hash = hash_func(key);
                    uint64_t slot = hash >> shift;
                    directory_array[slot] += (sizeof(Tuple) << 16); 
                    uint16_t tag = compute_tag(hash);
                    directory_array[slot] |= tag; // build the bloom filter
                }

                current = current->next;
            }

            uint64_t cur = (uint64_t)&adjacency_array[prev_count];
            uint64_t k = 64 - shift ;
            uint64_t start = (my_partition << k) / num_partitions;
            uint64_t end = ((my_partition + 1) << k) / num_partitions;

            for (uint64_t i = start ; i < end ; i++) {
                uint64_t tmp = directory_array[i] >> 16; // size of range[i] (bytes)
                directory_array[i] = (cur << 16) | ((uint16_t)directory_array[i]);
                cur += tmp;
            }

            current = my_list_head;      
            while (current) {
                size_t i = 0;
                size_t my_offset = 0;
                Tuple* mem = (Tuple*)current->mem;

                while (my_offset != current->offset) {
                    my_offset += sizeof(Tuple);
                    Tuple p = mem[i++];
                    uint32_t key = p.key;
                    uint64_t hash = hash_func(key);
                    uint64_t slot = hash >> shift;
                    Tuple* target = (Tuple*)(directory_array[slot] >> 16);
                    *target = p;
                    directory_array[slot] += (sizeof(Tuple) << 16);
                }

                current = current->next;
            }
        }

        for (int i = 0; i < num_threads; i++) {
            if (threads_level2[i].mem != nullptr) {
                free(threads_level2[i].mem);
            }
            delete[] threads_level3[i];
            delete[] threads_counts[i];
        }

        delete[] threads_level2;
        delete[] threads_level3;
        delete[] threads_counts;
        delete[] offsets;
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
        if (!could_contain(entry, hash))
            return false;
        *start = (Tuple*)(directory_array[slot - 1] >> 16);
        *end = (Tuple*)(entry >> 16);
        return true;
    }

    bool could_contain(uint16_t entry_filter, uint32_t hash_suffix) {
        uint16_t slot = hash_suffix >> (32 - 11);
        uint16_t tag = tags[slot];
        return !(tag & ~entry_filter);
    }

    uint64_t hash_func(uint32_t key) {
        return static_cast<uint64_t>(key) * 11400714819323198485ull;
    }

    uint16_t compute_tag(uint32_t hash_suffix) {
        uint16_t slot = hash_suffix >> (32 - 11);
        return tags[slot];
    }
};

// Gospers Hack https://programmingforinsomniacs.blogspot.com/2018/03/gospers-hack-explained.html
// used in init_tags 
}
