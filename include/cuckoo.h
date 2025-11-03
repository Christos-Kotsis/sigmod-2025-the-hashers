#pragma once

#include <set>
#include <utility>
#include <cstddef>

#include "my_pair.h"

namespace Cuckoo {

template <typename KT, typename VT>
struct BucketData {
    MyPair<KT, VT> pair;
    bool occupied = false;

    BucketData() = default;
    
    BucketData(const BucketData& other) = delete;
    
    BucketData& operator=(const BucketData& other) = delete;
    
    BucketData(BucketData&& other) noexcept
    : pair(std::move(other.pair)) 
    , occupied(other.occupied) {
        other.occupied = false;
    } 
    
    BucketData& operator=(BucketData&& other) noexcept {
        if (this != &other) {
            pair = std::move(other.pair); 
            occupied = other.occupied;
            other.occupied = false;
        }
        return *this;
    }
};


template <class KT, class VT, class Hash1=std::hash<KT>, class Hash2=std::hash<KT>, class Compare=std::equal_to<KT>>
class CuckooHT {
    private:
        Compare comp_func;
        Hash1 hash_func1;
        Hash2 hash_func2;
        BucketData<KT, VT>* array1;
        BucketData<KT, VT>* array2;
        size_t array_size;
        size_t total_occupied;
        std::set<KT> set;

        size_t nextPowerOfTwo(size_t num) {
            size_t power = 1;
            while (power < num) 
                power <<= 1;
            return power;
        }

        void allocate_arrays(void) {
            array1 = new BucketData<KT, VT>[array_size];
            array2 = new BucketData<KT, VT>[array_size];
        }

        void rehash() {
            BucketData<KT, VT>* old_array1 = array1;
            BucketData<KT, VT>* old_array2 = array2;
            size_t old_array_size = array_size;

            array_size <<= 1;
            allocate_arrays();
            total_occupied = 0;

            for(int i = 0; i < old_array_size; i++) 
                if(old_array1[i].occupied)
                    emplace(std::move(old_array1[i].pair.first), std::move(old_array1[i].pair.second));
            delete[] old_array1;
                    
            for(int i = 0; i < old_array_size; i++) 
                if(old_array2[i].occupied)
                    emplace(std::move(old_array2[i].pair.first), std::move(old_array2[i].pair.second));
            delete[] old_array2;
        }
    public:
        using MutableValueType = MyPair<KT, VT>;
        using ValueType = MyPair<const KT, VT>; // in order not to be changed outside of this namespace
        class Iterator { // only the necessary behavior
            public: 
                using MutableValueType = CuckooHT::MutableValueType;
                using MutablePointerType = MutableValueType*;
                using ValueType = CuckooHT::ValueType;
                using PointerType = ValueType*;

                Iterator(MutablePointerType ptr) 
                : MyPtr(reinterpret_cast<PointerType>(ptr)) {}
            
                bool operator==(const Iterator& other) const {
                    return MyPtr == other.MyPtr;
                }
        
                bool operator!=(const Iterator& other) const {
                    return MyPtr != other.MyPtr;
                }

                PointerType operator->() {
                    return MyPtr;
                }

            private:
                PointerType MyPtr;
        }; 

        CuckooHT() {
            array_size = 16;
            total_occupied = 0;
            allocate_arrays();
        };

        CuckooHT(size_t capacity) {
            array_size = nextPowerOfTwo(capacity);
            if (array_size == 0)
                array_size = 16;
            total_occupied = 0;
            allocate_arrays();
        }

        ~CuckooHT() {
            delete[] array1;
            delete[] array2;
        }
        
        template <typename K, typename V> 
        void emplace(K&& key, V&& value) {        
            using Tk = std::decay_t<decltype(key)>;
            using Vt = std::decay_t<decltype(value)>;
            if constexpr (not (std::is_same_v<Tk, KT> and std::is_same_v<Vt, VT>))
                throw std::runtime_error("wrong type of field");

            BucketData<KT, VT>* cur_array = array1;
            KT key_to_insert = std::forward<K>(key);
            VT value_to_insert = std::forward<V>(value);

            while(1) {
                // depending on the current array choose the appropriate hash function
                size_t hash_value = (cur_array == array1) ? hash_func1(key_to_insert) : hash_func2(key_to_insert);
                size_t idx = hash_value & (array_size-1);

                if (!cur_array[idx].occupied) {
                    cur_array[idx].occupied = true;
                    cur_array[idx].pair.first = std::move(key_to_insert);
                    cur_array[idx].pair.second = std::move(value_to_insert);

                    total_occupied++;
                    // this is not going to be called, just for completeness
                    if ((double)total_occupied / (2*array_size) > 0.5)
                        rehash();

                    set.clear();
                    return;
                } 
                else {
                    std::swap(key_to_insert, cur_array[idx].pair.first);
                    std::swap(value_to_insert, cur_array[idx].pair.second);
                    cur_array = (cur_array == array1) ? array2 : array1;
                    
                    // on this set, the evicted elements of the current insertion are stored, 
                    // in case an already existing element is inserted again a cycle is detected, rehash!
                    auto itr = set.insert(key_to_insert);
                    if(!itr.second) {
                        rehash();
                        set.clear();
                        return emplace(std::move(key_to_insert), std::move(value_to_insert));
                    }
                }
            }
        }    

        Iterator find(const KT& key_val) {
            if (total_occupied == 0)
                return end();

            size_t idx = hash_func1(key_val) & (array_size-1);
            if (array1[idx].occupied && comp_func(array1[idx].pair.first, key_val)) 
                return Iterator(&array1[idx].pair);

            idx = hash_func2(key_val) & (array_size-1);
            if (array2[idx].occupied && comp_func(array2[idx].pair.first, key_val)) 
                return Iterator(&array2[idx].pair);
            
            return end();
        }

        Iterator end() {
            return Iterator(nullptr);
        }

        // test functions
        size_t get_total_occupied(){
            return total_occupied;
        }

        size_t get_array_size(){
            return array_size;
        }
};

}
