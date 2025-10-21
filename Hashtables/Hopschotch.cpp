#include <utility> /* pair */
#include <optional> /* optional */
#include <cstddef> /* size_t = unsigned long */
#include <iostream> /* cout , endl */
#include <set>

#define H 4

template <class KT, class VT>
struct BucketData {
    std::pair<KT, VT> pair;
    bool is_empty = true;
    int bitmap[H] = {0}; 
};

template<class HopschotchHT>
class HopschotchHTIterator {
    public:
        using ItType = class HopschotchHT::ItType;
        using PointerType = ItType*;

        HopschotchHTIterator(PointerType ptr) : MyPtr(ptr) {}

        bool operator==(const HopschotchHTIterator& other) const {
            return MyPtr == other.MyPtr;
        }

        bool operator!=(const HopschotchHTIterator& other) const {
            return MyPtr != other.MyPtr;
        }

        PointerType operator->() {
            return MyPtr;
        }
        
    private:
        PointerType MyPtr;
};

template <class KT, class VT, class Hash=std::hash<KT>, class Compare=std::equal_to<KT>>
class HopschotchHT {
    private:
        Compare comp;
        Hash hash;
        BucketData<KT, VT>* array = NULL;
        size_t array_size = 0;
        size_t non_empty = 0;

        void allocate_array(void) {
            array = new BucketData<KT, VT>[array_size];
            if (!array) {
                std::cerr << "Error allocating memory" << std::endl;
                exit(EXIT_FAILURE);
            }
        }
        
        size_t nextPowerOfTwo(size_t num) {
            size_t power = 1;
            while (power < num) 
                power <<= 1;
            return power;
        }


    public:
        using ItType = std::pair<KT, VT>;
        using Iterator = HopschotchHTIterator<HopschotchHT<KT, VT, Hash, Compare>>;

        HopschotchHT(size_t capacity) {
            array_size = nextPowerOfTwo(capacity);
            allocate_array();
        }

        ~HopschotchHT() {
            if (array_size) 
                delete[] array;
        }

        // epistrefei an to u einai sthn geitonia tou v
        bool is_neighbor(u, v) {
            if (u >= v)  
                return u - v + 1 <= H;
            else 
                return array_size - v + u + 1 <= H;
        }   
        
        // (u = 2, v = 5) -> 8 - 5 + 2 + 1 = 6 <= 4
        // (u = 1, v = 5) -> 8 - 5 + 1 + 1 = 5 <= 4
        // u = 5, v = 2, 5 - 2 + 1 = 4 <= 4 
        // [0,1,2,3,4,5,6,7]
        template <class KArg, class VArg>
        bool emplace(KArg&& key, VArg&& value) { 
            if (array_size == 0)
                return false;
            
            
            size_t idx = hash(key);
            size_t k; 
            for (k = idx; !array[k].is_empty; k++);
            
            if()

            array[idx],is_empty = false;
            array[idx].pair.first = std::forward<KArg>(key);
            array[idx].pair.second = std::forward<VArg>(value);
            array[idx].bitmap[i] = 1;
            return true;
        }

        Iterator find(const KT& key_val) {
            if(array_size == 0)
                return end();

            size_t idx = hash(key_val);
            for (int i = 0; i < H; i++) {
                if (array[idx].bitmap[i] && comp(array[(idx+i) % array_size].pair.first, key_val)){
                    return Iterator(&array[(idx+i) % array_size].pair);
                }
            }
            
            return end();
        }

        void rehash() {
            
        }

        Iterator begin() {
            return (!array_size) ? end() : Iterator(&array[0].pair);
        }

        Iterator end() {
            return Iterator(&array[array_size].pair);
        }
};

int main() {
    return 0;
}