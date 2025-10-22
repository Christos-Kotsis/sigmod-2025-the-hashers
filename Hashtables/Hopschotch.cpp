// #pragma once

#include <vector>
#include <utility>
#include <optional> 
#include <cstddef>
#include <iostream>
#include <cstdint>
// #include "my_pair.h"

namespace Hopschotch {

const int H = 64;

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
    bool occupied;
    uint64_t bitmap = 0;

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

template <  typename KT, 
            typename VT, 
            typename Hash=std::hash<KT>, 
            typename Compare=std::equal_to<KT>
        >
class HopschotchHT {
    private:
        Hash hash_func;
        Compare comp_func;
        BucketData<KT, VT>* array; 
        size_t array_size;
        uint64_t mask_full = 0xffffffffffffffff;
        uint64_t mask = 0x8000000000000000;

        size_t nextPowerOfTwo(size_t num) {
            size_t power = 1;
            while (power < num) 
                power <<= 1;
            return power;
        }

        int dist(size_t u, size_t v) {
            return (u >= v) ? u - v : array_size - v + u;
        }  

        size_t find_furthest_neighbor(size_t idx) {
            return (idx - (H - 1) >= 0) ? idx - (H - 1) :  array_size - (H - 1) + idx;   
        }  

        void rehash() {
            BucketData<KT, VT>* old_array = array;
            size_t old_array_size = array_size;

            array_size *= 2;
            array = new BucketData<KT, VT>[array_size];
            
            for (size_t i = 0; i < old_array_size; i++) 
                if (old_array[i].occupied)
                    emplace(std::move(old_array[i].pair.first), std::move(old_array[i].pair.second));

            delete[] old_array;
        } 
    
    public:
        using MutableValueType = MyPair<KT, VT>;
        using ValueType = MyPair<const KT, VT>;
        class Iterator { // only the necessary behavior
            public: 
                using MutableValueType = HopschotchHT::MutableValueType;
                using MutablePointerType = MutableValueType*;
                using ValueType = HopschotchHT::ValueType;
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

        HopschotchHT(size_t capacity) {
            array_size = nextPowerOfTwo(2*capacity);
            if (array_size < H)
                array_size = H; 
            array = new BucketData<KT, VT>[array_size];
        }

        ~HopschotchHT() {
            if (array_size)
                delete[] array;
        }

        template <typename K, typename V> 
        bool emplace(K&& key, V&& value) {
            if (array_size == 0)
                return false;

            using Tk = std::decay_t<decltype(key)>;
            using Vt = std::decay_t<decltype(value)>;
            if constexpr (not (std::is_same_v<Tk, KT> and std::is_same_v<Vt, VT>))
                throw std::runtime_error("wrong type of field");

            size_t idx = hash_func(key) % array_size;
            while (array[idx].bitmap == mask_full) {
                rehash();
                idx = hash_func(key) % array_size; 
            }

            size_t k;
            for (k = idx; array[k].occupied; k = (k+1) % array_size);

            int distance;
            while ((distance = dist(k, idx)) > H-1) {
                size_t j = find_furthest_neighbor(k);
                
                for (int i = 0; i < H-1; i++, j = (j+1) % array_size) {    
                    if (array[j].bitmap == 0) 
                        continue;
                    
                    int m;
                    for (m = 0; array[j].bitmap & (mask >> m) == 0; m++);                    
                    size_t real_m = (j + m) % array_size;
                    
                    std::swap(array[real_m].pair.first, array[k].pair.first);
                    std::swap(array[real_m].pair.second, array[k].pair.second);
                    std::swap(array[real_m].occupied, array[k].occupied);
                    
                    // sthn thesi m bazoume 0
                    // sthn thesi tou k mpainei 1
                    array[j].bitmap &= (mask_full ^ (mask >> m));
                    array[j].bitmap |= (mask >> dist(k, j));
                    
                    k = real_m;
                    break;
                }

            }

            array[idx].bitmap |= (mask >> distance);
            array[k].pair.first = std::forward<K>(key);
            array[k].pair.value = std::forward<V>(value);
            array[k].occupied = true;
            return true;
        }

        Iterator find(const KT& key_val) {
            if (array_size == 0)
                return end();
            
            size_t idx = hash_func(key_val);
            uint64_t bmap = array[idx].bitmap;

            for (int i = 0; i < H; i++, bmap <<= 1) 
                if ((bmap & mask) && comp_func(array[(idx+i) % array_size].pair.first, key_val)) 
                    return Iterator(&array[(idx+i) % array_size].pair);

            return end();
        }

        Iterator begin() {
            return (array_size == 0) ? end() : Iterator(&array[0].pair);
        }

        Iterator end() {
            return Iterator(nullptr);
        }
};

}