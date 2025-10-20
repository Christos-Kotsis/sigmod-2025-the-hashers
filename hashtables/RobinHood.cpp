#include <vector> /* vector */
#include <utility> /* pair */
#include <optional> /* optional */
#include <cstddef> /* size_t = unsigned long */
#include <iostream> /* cout , endl */

template <class KT, class VT>
struct BucketData {
    std::pair<KT, VT> pair;
    size_t psl = 0;
    bool is_empty = true;
};

template<class RobinHoodHT>
class RobinHoodHTIterator {
    public: 
        using ItType = typename RobinHoodHT::ItType;
        using PointerType = ItType*;
        using ReferenceType = ItType&;

        RobinHoodHTIterator(PointerType ptr) : MyPtr(ptr) {}
    
        bool operator==(const RobinHoodHTIterator& other) const {
            return MyPtr == other.MyPtr;
        }
 
        bool operator!=(const RobinHoodHTIterator& other) const {
            return MyPtr != other.MyPtr;
        }

        PointerType operator->() {
            return MyPtr;
        }

    private:
        PointerType MyPtr;
};

template <class KT, class VT, class Hash=std::hash<KT>, class Compare=std::equal_to<KT>>
class RobinHoodHT {
    private:
        Hash hasher;
        Compare comp;
        BucketData<KT, VT>* array = NULL;
        size_t array_size = 0;

        size_t nextPowerOfTwo(size_t num) {
            size_t power = 1;
            while (power < num) 
                power <<= 1;
            return power;
        }
        
    public:
        using ItType = std::pair<KT, VT>;
        using Iterator = RobinHoodHTIterator<RobinHoodHT<KT, VT, Hash, Compare>>;
    
        RobinHoodHT(size_t capacity): array_size(nextPowerOfTwo(capacity)) {
            array = new BucketData<KT, VT>[array_size];
            if (!array) {
                std::cerr << "Error allocating memory" << std::endl;
                exit(EXIT_FAILURE);
            }
        }

        ~RobinHoodHT() {
            if (array_size)
                delete[] array;
        }
        
        template <class KArg, class VArg>
        bool emplace(KArg&& key, VArg&& value) {
            if (!array_size) 
                return false;

            using Tk = std::decay_t<decltype(key)>;
            using Tv = std::decay_t<decltype(value)>;
            
            if constexpr (not (std::is_same_v<Tk, KT> and std::is_same_v<Tv, VT>))
                throw std::runtime_error("wrong type of field");

            size_t idx = hasher(key) % array_size;
            size_t cur_psl = 0;
            if (!array[idx].is_empty) {
                if (comp(key, array[idx].pair.first)) // no duplicates allowed
                    return false;
                
                for (idx = (idx+1) % array_size, cur_psl = 1; ;idx = (idx+1) % array_size, cur_psl++) {
                    if (array[idx].is_empty) 
                        break;
                    else if (comp(key, array[idx].pair.first))
                        return false;    

                    if (array[idx].psl < cur_psl) {                    
                        BucketData<KT,VT> temp = array[idx], temp2{.is_empty = false};
                        for(int k=(idx+1) % array_size; !temp2.is_empty; k = (k+1) % array_size){
                            temp2 = std::move(array[k]);
                            array[k] = std::move(temp);
                            array[k].psl++;
                            temp = std::move(temp2);
                        }
                        break; // not so cache-aware
                    }
                }
            }
            array[idx].is_empty = false;
            array[idx].pair.first = std::forward<KArg>(key);
            array[idx].pair.second = std::forward<VArg>(value);
            array[idx].psl = cur_psl;
            return true;
        }

        Iterator find(const KT& key_val) {
            if (array_size == 0)
                return end();

            size_t idx = hasher(key_val) % array_size;            
            for (size_t i = idx, cur_psl = 0; ;i = (i+1) % array_size, cur_psl++) {
                if (array[i].is_empty || array[i].psl < cur_psl)
                    return end();

                if (comp(array[i].pair.first, key_val)) 
                    return Iterator(&array[i].pair);
            }
        }

        Iterator begin() {
            return (!array_size) ? end() : Iterator(&array[0].pair);
        }

        Iterator end() {
            return Iterator(&array[array_size].pair);
        }
};

int main(void) {
    std::cout << "Test: true\n";
    return 0;
}