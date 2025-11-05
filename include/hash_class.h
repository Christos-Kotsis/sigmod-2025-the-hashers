#include <cstdint>
#include <cstring>
#include <type_traits>
#include <string>
#include <cstddef>

namespace HashClass {

template <typename T>
struct FastHash {
    size_t operator()(const T& key) const {
        if constexpr (std::is_integral_v<T>)
            return mix(static_cast<uint64_t>(key));
        else if constexpr (std::is_same_v<T, std::string>)
            return hash_bytes(key.data(), key.size());
        else
            return std::hash<T>{}(key);
    }

private:
    static uint64_t mix(uint64_t x) {
        x ^= x >> 15;
        x *= 0xff51afd7ed558ccdULL;
        x ^= x >> 15;
        x *= 0xc4ceb9fe1a85ec53ULL;
        x ^= x >> 15;
        return x;
    }

    static uint64_t hash_bytes(const void* data, size_t len) {
        const uint8_t* ptr = static_cast<const uint8_t*>(data);
        uint64_t hash = 0xcbf29ce484222325ULL;
        for (size_t i = 0; i < len; ++i) {
            hash ^= ptr[i];
            hash *= 0x100000001b3ULL;
        }
        return mix(hash);
    }
};

template<typename T>
struct TinyHash {
    size_t operator()(const T& key) const {
        if constexpr (std::is_same_v<T, std::string>) {
            size_t h = 0;
            for (char c : key) 
                h = h * 31 + c;
            return h;
        } else {
            size_t h = static_cast<size_t>(key);
            h ^= h >> 16;
            return h * 0x45d9f3b;
        }
    }
};

template<typename T>
struct Hasher {
    size_t operator()(const T& key) const {
        if constexpr (std::is_same_v<T, uint32_t>)
            return hash32(static_cast<uint32_t>(key));
        else if constexpr (std::is_same_v<T, uint64_t>)
            return hash64(static_cast<uint64_t>(key));
        else
            return std::hash<T>{}(key);
    }
private:
    static uint64_t hash32(uint32_t key) {
        uint64_t k = 0x8648DBDB;         
        return key * ((k << 32) + 1);     
    }

    static uint64_t hash64(uint64_t key) {
        uint64_t k = 0x8648DBDB;          
        return key * ((k << 32) + 1);
    }
};

// used only for tests 
struct IntIdentityHasher {
    template<typename T>
    size_t operator()(const T& key) const {
        static_assert(std::is_integral_v<T>, "IntIdentityHasher only supports integral types");
        return static_cast<size_t>(key);
    }
};

}