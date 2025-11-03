#pragma once

#include <utility>
#include <cstddef>
#include <cinttypes>
#include <cstdint>

#include "my_pair.h"

namespace Hopschotch {

const int H = 16;

template <typename KT, typename VT>
struct BucketData {
    MyPair<KT, VT> pair;
    bool occupied = false;
    uint16_t bitmap = 0;

    BucketData() = default;
    
    BucketData(const BucketData& other) = delete;
    
    BucketData& operator=(const BucketData& other) = delete;
    
    // bitmap is a per-bucket structure, independent of its current data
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

template <typename KT, typename VT, typename Hash=std::hash<KT>, typename Compare=std::equal_to<KT>>
class HopschotchHT {
    private:
        Hash hash_func;
        Compare comp_func;
        BucketData<KT, VT>* array; 
        size_t array_size;
        size_t total_occupied; 
        uint16_t mask_full_set = 0xffff;
        uint16_t mask_msb_set = mask_full_set << 15;

        size_t nextPowerOfTwo(size_t num) {
            size_t power = 1;
            while (power < num) 
                power <<= 1;
            return power;
        }

        // compute the distance from v to u 
        int dist(size_t u, size_t v) {
            return (u >= v) ? u - v : array_size + u - v;
        }  

        // find the index which has the idx as its (H-1)th neighbor
        size_t find_furthest_neighbor(size_t idx) {
            return (idx >= H - 1) ? idx - (H - 1) :  array_size + idx - (H - 1);   
        }  

        void rehash() {
            BucketData<KT, VT>* old_array = array;
            size_t old_array_size = array_size;

            array_size <<= 1;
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

        HopschotchHT() {
            array_size = 16;
            total_occupied = 0;
            array = new BucketData<KT, VT>[array_size];
        }

        HopschotchHT(size_t capacity) {
            array_size = nextPowerOfTwo(2*capacity);
            if (array_size < H)
                array_size = H; 
            total_occupied = 0;
            array = new BucketData<KT, VT>[array_size];
        }

        ~HopschotchHT() {
            delete[] array;
        }

        template <typename K, typename V> 
        void emplace(K&& key, V&& value) {
            using Tk = std::decay_t<decltype(key)>;
            using Vt = std::decay_t<decltype(value)>;
            if constexpr (not (std::is_same_v<Tk, KT> and std::is_same_v<Vt, VT>))
                throw std::runtime_error("wrong type of field");
            
            size_t tmp = array_size - 1;
            size_t idx = hash_func(key) & tmp;
            size_t bmap = array[idx].bitmap;

            // if the neighborhood is full, an empty bucket 
            // is not going to be created with shifts, rehash! 
            while (bmap == mask_full_set) { 
                rehash();
                idx = hash_func(key) & tmp; 
                bmap = array[idx].bitmap;
            }

            // find the first empty bucket
            size_t k;
            for (k = idx; array[k].occupied; k = (k+1) & tmp);

            int distance, m, distance_k;
            size_t j;
            bool found;
            while ((distance = dist(k, idx)) > H-1) {
                j = find_furthest_neighbor(k);
                found = false;
                
                for (distance_k = H-1; distance_k > 0; distance_k--, j = (j+1) & tmp) {
                    if (array[j].bitmap == 0) // no neighbor found for shift 
                        continue;
                    
                    // find the first empty bucket of j's neighborhood 
                    for (m = 0; ((array[j].bitmap & (mask_msb_set >> m)) == 0); m++);                    
                    if (m >= distance_k) // the empty bucket is not closer to idx than k 
                        continue;

                    size_t real_m = (j + m) & tmp;
                    array[k] = std::move(array[real_m]);
                    
                    // unset the (m)th bit of the bitmap
                    array[j].bitmap &= ~(mask_msb_set >> m);
                    // set the (distance_k)th bit of the bitmap
                    array[j].bitmap |= (mask_msb_set >> distance_k);
                    
                    k = real_m;
                    found = true;
                    break;
                }

                // no empty bucket exists in the neighborhood of 
                // j which is closer to k than idx, rehash !
                if (!found) {
                    rehash();
                    return emplace(std::forward<K>(key), std::forward<V>(value));
                }
            }
            
            array[idx].bitmap |= (mask_msb_set >> distance); // set the (distance)th bit of the bitmap
            array[k].pair.first = std::forward<K>(key);
            array[k].pair.second = std::forward<V>(value);
            array[k].occupied = true;

            total_occupied++; 
            // this is not going to be called, just for completeness
            if ((double) total_occupied / array_size > 0.5)
                rehash();
        }

        Iterator find(const KT& key_val) {
            if (total_occupied == 0)
                return end();
            
            size_t tmp = array_size-1;
            size_t idx = hash_func(key_val) & tmp;
            uint16_t bmap = array[idx].bitmap;

            if (bmap == 0)
                return end();

            size_t real_i;
            for (int i = 0; i < H; i++) {
                real_i = (idx+i) & tmp;
                if ((bmap & (mask_msb_set >> i)) && comp_func(array[real_i].pair.first, key_val))  
                    return Iterator(&array[real_i].pair);
            }

            return end();
        }

        Iterator end() {
            return Iterator(nullptr);
        }

        // test functions
        size_t get_total_occupied() const {
            return total_occupied;
        }

        size_t get_array_size() const {
            return array_size;
        }

        uint16_t get_bitmap_at(int bucket) const {
            return array[bucket].bitmap;
        }
};

}