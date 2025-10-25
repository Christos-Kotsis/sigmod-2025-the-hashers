// #pragma once

#include <set>
#include <vector>
#include <utility>
#include <optional> 
#include <cstddef>
#include <iostream>
#include <bit>
// #include "my_pair.h"

namespace Cuckoo {

template <  typename KT, 
            typename VT
        >
struct MyPair {
    KT first;
    VT second;

    MyPair() = default;

    MyPair(const MyPair& other) = delete;
    
    MyPair& operator=(const MyPair& other) = delete;
    
    MyPair(MyPair&& other) noexcept
    : first(std::move(other.first))
    , second(std::move(other.second)) {}

    MyPair& operator=(MyPair&& other) noexcept {
        if (this != &other) {
            first = std::move(other.first);
            second = std::move(other.second);
        }
        return *this;
    };
};

template <  typename KT, 
            typename VT
        >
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


template <  class KT, 
            class VT, 
            class Hash1=std::hash<KT>, 
            class Hash2=std::hash<KT>, 
            class Compare=std::equal_to<KT>
        >
class CuckooHT {
    private:
        Compare comp_func;
        Hash1 hash_func1;
        Hash2 hash_func2;
        BucketData<KT, VT>* array1 = NULL;
        BucketData<KT, VT>* array2 = NULL;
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
        using ValueType = MyPair<const KT, VT>;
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

        CuckooHT(size_t capacity) {
            array_size = nextPowerOfTwo(capacity);
            allocate_arrays();
        }

        ~CuckooHT() {
            if (array_size) {
                delete[] array1;
                delete[] array2;
            }
        }
        
        template <typename K, typename V> 
        bool emplace(K&& key, V&& value) {
            if (array_size == 0 || find(key) != end())
                return false;
        
            using Tk = std::decay_t<decltype(key)>;
            using Vt = std::decay_t<decltype(value)>;
            if constexpr (not (std::is_same_v<Tk, KT> and std::is_same_v<Vt, VT>))
                throw std::runtime_error("wrong type of field");

            BucketData<KT, VT>* cur_array = array1;
            KT key_to_insert = std::forward<K>(key);
            VT value_to_insert = std::forward<V>(value);

            while(1) {
                size_t hash_value = (cur_array == array1) ? hash_func1(key_to_insert) : hash_func2(key_to_insert);
                size_t idx = hash_value & (array_size-1);

                if (!cur_array[idx].occupied) {
                    cur_array[idx].occupied = true;
                    cur_array[idx].pair.first = std::move(key_to_insert);
                    cur_array[idx].pair.second = std::move(value_to_insert);
                    set.clear();
                    return true;
                } 
                else {
                    std::swap(key_to_insert, cur_array[idx].pair.first);
                    std::swap(value_to_insert, cur_array[idx].pair.second);
                    cur_array = (cur_array == array1) ? array2 : array1;

                    auto itr = set.insert(key_to_insert);
                    if(!itr.second) {
                        rehash();
                        set.clear();
                        return emplace(std::move(key_to_insert), std::move(value_to_insert));
                    }
                }
            }
            
            set.clear();
        }    

        Iterator find(const KT& key_val) {
            if (array_size == 0)
                return end();

            size_t idx = hash_func1(key_val) & (array_size-1);
            if (array1[idx].occupied && comp_func(array1[idx].pair.first, key_val)) 
                return Iterator(&array1[idx].pair);

            idx = hash_func2(key_val) & (array_size-1);
            if (array2[idx].occupied && comp_func(array2[idx].pair.first, key_val)) 
                return Iterator(&array2[idx].pair);
            
            return end();
        }

        Iterator begin() {
            return (array_size == 0) ? end() : Iterator(&array1[0].pair);
        }

        Iterator end() {
            return Iterator(nullptr);
        }
};

}