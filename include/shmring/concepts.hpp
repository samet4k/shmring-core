#pragma once

#include <concepts>
#include <type_traits>

namespace shmring {

template<typename T>
concept ShmRingElement =
    std::is_trivially_copyable_v<T> && std::is_standard_layout_v<T>;

} // namespace shmring