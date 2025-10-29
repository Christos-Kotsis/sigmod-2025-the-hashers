#pragma once

#include <utility>

template <typename KT, typename VT>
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