#pragma once

#include <utility>  
#include <cstddef>  

#include "my_pair.h"

namespace RobinHood {

template <typename KT, typename VT>
struct BucketData {
    MyPair<KT, VT> pair;
    size_t psl = 0;
    bool occupied = false;

    BucketData() = default;
    
    BucketData(const BucketData& other) = delete;
    
    BucketData& operator=(const BucketData& other) = delete;
    
    BucketData(BucketData&& other) noexcept
    : pair(std::move(other.pair)) 
    , psl(other.psl) 
    , occupied(other.occupied) {
        other.psl = 0;
        other.occupied = false;
    } 
    
    BucketData& operator=(BucketData&& other) noexcept {
        if (this != &other) {
            pair = std::move(other.pair); 
            psl = other.psl; 
            occupied = other.occupied;
            other.psl = 0;
            other.occupied = false;
        }
        return *this;
    }
};

template <typename KT, typename VT, typename Hash=std::hash<KT>, typename Compare=std::equal_to<KT>>
class RobinHoodHT {
    private:
        Hash hash_func;
        Compare comp_func;
        BucketData<KT, VT>* array; 
        size_t array_size;
        size_t total_occupied;

        size_t nextPowerOfTwo(size_t num) {
            size_t power = 1;
            while (power < num) 
                power <<= 1;
            return power;
        }

        void rehash() {
            BucketData<KT, VT>* old_array = array;
            size_t old_array_size = array_size;

            array_size <<= 1;
            array = new BucketData<KT, VT>[array_size];
            total_occupied = 0;

            for (size_t i = 0; i < old_array_size; i++) 
                if (old_array[i].occupied) 
                    emplace(std::move(old_array[i].pair.first), std::move(old_array[i].pair.second));

            delete[] old_array;
        }

    public:
        using MutableValueType = MyPair<KT, VT>;
        using ValueType = MyPair<const KT, VT>;
        class Iterator { 
            public: 
                using MutableValueType = RobinHoodHT::MutableValueType;
                using MutablePointerType = MutableValueType*;
                using ValueType = RobinHoodHT::ValueType;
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

        RobinHoodHT() {
            array_size = 16;
            total_occupied = 0;
            array = new BucketData<KT, VT>[array_size];
        }

        RobinHoodHT(size_t capacity) {
            array_size = nextPowerOfTwo(2*capacity);
            if (array_size == 0)
                array_size = 16; 
            total_occupied = 0;
            array = new BucketData<KT, VT>[array_size];
        }

        ~RobinHoodHT() {
            delete[] array;
        }

        template <typename K, typename V> 
        bool emplace(K&& key, V&& value) {
            using Tk = std::decay_t<decltype(key)>;
            using Vt = std::decay_t<decltype(value)>;
            if constexpr (not (std::is_same_v<Tk, KT> and std::is_same_v<Vt, VT>))
                throw std::runtime_error("wrong type of field");

            size_t idx = hash_func(key) & (array_size-1);
            size_t psl = 0;

            KT key_to_insert = std::forward<K>(key);
            VT value_to_insert = std::forward<V>(value);
            bool swap_done = false;

            while (array[idx].occupied) {
                if (!swap_done && array[idx].psl == psl && comp_func(array[idx].pair.first, key_to_insert))
                    return false;

                if (array[idx].psl < psl) {
                    swap_done = true;
                    std::swap(array[idx].pair.first, key_to_insert);
                    std::swap(array[idx].pair.second, value_to_insert);
                    std::swap(array[idx].psl, psl);
                }
                idx = (idx+1) & (array_size-1);
                psl++;
            }

            array[idx].occupied = true;
            array[idx].psl = psl;
            array[idx].pair.first = std::move(key_to_insert);
            array[idx].pair.second = std::move(value_to_insert);
            total_occupied++;

            if ((double)total_occupied / array_size > 0.5)
                rehash();
            
            return true;
        }

        Iterator find(const KT& key_val) {
            if (total_occupied == 0)
                return end();

            size_t idx = hash_func(key_val) & (array_size-1);            
            for (size_t i = idx, cur_psl = 0; ;i = (i+1) & (array_size-1), cur_psl++) {
                if (!array[i].occupied || array[i].psl < cur_psl)
                    return end();

                if (array[i].psl == cur_psl && comp_func(array[i].pair.first, key_val))
                    return Iterator(&array[i].pair);
            }
        }

        Iterator end() {
            return Iterator(nullptr);
        }

        // test functions
        size_t get_psl(const KT& key_val) {
            size_t idx = hash_func(key_val) & (array_size-1);            
            for (size_t i = idx, cur_psl = 0; ; i = (i+1) & (array_size-1), cur_psl++) {
                if (!array[i].occupied || array[i].psl < cur_psl)
                    return -1;

                if (array[i].psl == cur_psl && comp_func(array[i].pair.first, key_val))
                    return cur_psl;
            }

            return -1;
        }

        size_t get_total_occupied() const {
            return total_occupied;
        }

        size_t get_array_size() const {
            return array_size;
        }
};

}
