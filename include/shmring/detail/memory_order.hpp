#pragma once

#include <atomic>

namespace shmring::detail {

// SPSC ring buffer memory-order plan:
//
// | Operation              | Order    | Rationale                              |
// |------------------------|----------|----------------------------------------|
// | Load own index         | relaxed  | Only the local process writes it       |
// | Load peer index        | acquire  | Synchronizes with peer's release store |
// | Store own index        | release  | Publishes prior slot writes to peer    |

inline constexpr std::memory_order k_relaxed = std::memory_order_relaxed;
inline constexpr std::memory_order k_acquire = std::memory_order_acquire;
inline constexpr std::memory_order k_release = std::memory_order_release;

} // namespace shmring::detail