#include <utility> /* pair */
#include <optional> /* optional */
#include <cstddef> /* size_t = unsigned long */
#include <iostream> /* cout , endl */
#include <set>

template <class KT>
struct MyHash {
    size_t operator()(KT value) const {
        size_t tmp = std::hash<KT>(value);
        return (size_t) std::hash<size_t>(tmp);
    }
};

template <class KT, class VT>
struct BucketData {
    std::pair<KT, VT> pair;
    bool is_empty = true;
};

template<class CuckooHT>
class CuckooHTIterator {
    public:
        using ItType = class CuckooHT::ItType;
        using PointerType = ItType*;

        CuckooHTIterator(PointerType ptr) : MyPtr(ptr) {}

        bool operator==(const CuckooHTIterator& other) const {
            return MyPtr == other.MyPtr;
        }

        bool operator!=(const CuckooHTIterator& other) const {
            return MyPtr != other.MyPtr;
        }

        PointerType operator->() {
            return MyPtr;
        }
        
    private:
        PointerType MyPtr;
};

template <class KT, class VT, class Hash1=std::hash<KT>, class Hash2=std::hash<KT>, class Compare=std::equal_to<KT>>
class CuckooHT {
    private:
        Compare comp;
        Hash1 hash_1;
        Hash2 hash_2;
        std::set<KT> set;
        BucketData<KT, VT>* array1 = NULL;
        BucketData<KT, VT>* array2 = NULL;
        size_t array_size = 0;
        size_t non_empty = 0;

        size_t nextPowerOfTwo(size_t num) {
            size_t power = 1;
            while (power < num) 
                power <<= 1;
            return power;
        }

        void allocate_arrays(void) {
            array1 = new BucketData<KT, VT>[array_size];
            if (!array1) {
                std::cerr << "Error allocating memory" << std::endl;
                exit(EXIT_FAILURE);
            }

            array2 = new BucketData<KT, VT>[array_size];
            if (!array2) {
                std::cerr << "Error allocating memory" << std::endl;
                exit(EXIT_FAILURE);
            }
        }
        
    public:
        using ItType = std::pair<KT, VT>;
        using Iterator = CuckooHTIterator<CuckooHT<KT, VT, Hash1, Hash2, Compare>>;

        CuckooHT(size_t capacity): array_size(nextPowerOfTwo(capacity)) {
            allocate_arrays();
        }

        ~CuckooHT() {
            if (array_size) {
                delete[] array1;
                delete[] array2;
            }
        }
        
        template <class KArg, class VArg>
        bool emplace(KArg&& key, VArg&& value) { 
            if (!array_size || find(key) != end())   
                return false;

            using Tk = std::decay_t<decltype(key)>;
            using Tv = std::decay_t<decltype(value)>;
            
            if constexpr (not (std::is_same_v<Tk, KT> and std::is_same_v<Tv, VT>))
                throw std::runtime_error("wrong type of field");

            non_empty++;
            double load_factor = (double)non_empty / array_size;
            if (load_factor > 0.5) 
                rehash();

            BucketData<KT, VT>* cur_array = array1;
            KT key_to_insert = std::forward<KArg>(key);
            VT value_to_insert = std::forward<VArg>(value);
            while(true) {
                size_t hash_value = (cur_array == array1) ? hash_1(key) : hash_2(key);
                size_t idx = hash_value % array_size;
                if (cur_array[idx].is_empty) {
                    cur_array[idx].is_empty = false;
                    cur_array[idx].pair.first = std::move(key_to_insert);
                    cur_array[idx].pair.second = std::move(value_to_insert);
                    return true;
                } else {
                    std::swap(key_to_insert, cur_array[idx].pair.first);
                    std::swap(value_to_insert, cur_array[idx].pair.second);
                    cur_array = (cur_array == array1) ? array2 : array1;
                    auto itr = set.insert(key_to_insert);

                    if(!itr.second) {
                        rehash();
                        set.clear();
                        return emplace(key_to_insert, value_to_insert);
                    }
                }
            }
            set.clear();
        }

        Iterator find(const KT& key_val) {
            if (array_size == 0)
                return end();

            size_t idx = hash_1(key_val) % array_size;
            if (!array1[idx].is_empty && comp(array1[idx].pair.first, key_val)) 
                return Iterator(&array1[idx].pair);

            idx = hash_2(key_val) % array_size;
            if (!array2[idx].is_empty && comp(array2[idx].pair.first, key_val)) 
                return Iterator(&array2[idx].pair);
            
            return end();
        }

        void rehash() {
            BucketData<KT, VT>* old_array1 = array1;
            BucketData<KT, VT>* old_array2 = array2;
            size_t old_array_size = array_size;

            array_size *= 2;
            allocate_arrays();

            for(int i = 0; i < old_array_size; i++) 
                if(!old_array1[i].is_empty) 
                    emplace(old_array1[i].pair.first, old_array1[i].pair.second);
                
            for(int i = 0; i < old_array_size; i++) 
                if(!old_array2[i].is_empty) 
                    emplace(old_array2[i].pair.first, old_array2[i].pair.second);

            delete[] old_array1;
            delete[] old_array2;
        }

        Iterator begin() {
            return (!array_size) ? end() : Iterator(&array1[0].pair);
        }

        Iterator end() {
            return Iterator(&array2[array_size].pair);
        }
};

int main() {
    return 0;
}