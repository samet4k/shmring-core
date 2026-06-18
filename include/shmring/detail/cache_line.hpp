#pragma once

#include "platform.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace shmring::detail {

template<typename T>
struct alignas(cache_line_size) CacheLineAtomic {
    static_assert(std::atomic<T>::is_always_lock_free,
                  "shmring requires lock-free atomics in shared memory");

    std::atomic<T> value{};

    [[nodiscard]] T load(std::memory_order order) const noexcept {
        return value.load(order);
    }

    void store(T desired, std::memory_order order) noexcept {
        value.store(desired, order);
    }
};

template<typename T>
struct alignas(cache_line_size) CacheLinePadded {
    T data{};
    static_assert(sizeof(T) <= cache_line_size,
                  "padded payload must fit within one cache line");
};

} // namespace shmring::detail