#pragma once

#include <cstddef>
#include <cstdint>

namespace shmring::detail {

#if defined(_WIN32)
inline constexpr bool is_windows = true;
inline constexpr bool is_posix   = false;
#else
inline constexpr bool is_windows = false;
inline constexpr bool is_posix   = true;
#endif

inline constexpr std::size_t cache_line_size = 64;

inline constexpr std::uint32_t segment_magic   = 0x534D5247; // "SMRG"
inline constexpr std::uint16_t segment_version = 1;

} // namespace shmring::detail