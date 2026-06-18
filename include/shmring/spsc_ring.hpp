#pragma once

#include "concepts.hpp"
#include "detail/cache_line.hpp"
#include "detail/memory_order.hpp"
#include "detail/platform.hpp"
#include "shared_memory.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace shmring {

enum class Role { Producer, Consumer };

namespace detail {

struct alignas(cache_line_size) SegmentHeader {
    std::uint32_t magic{segment_magic};
    std::uint16_t version{segment_version};
    std::uint16_t reserved{0};
    std::uint32_t capacity{0};
    std::uint32_t element_size{0};
};

struct ControlBlock {
    CacheLineAtomic<std::uint64_t> write_index{};
    CacheLineAtomic<std::uint64_t> read_index{};
};

template<ShmRingElement T, std::size_t Capacity>
struct SegmentLayout {
    static_assert(Capacity > 0, "capacity must be positive");
    static_assert((Capacity & (Capacity - 1)) == 0, "capacity must be a power of two");

    SegmentHeader header{};
    ControlBlock  control{};
    T             buffer[Capacity]{};
};

inline void validate_header(const SegmentHeader& header, std::size_t expected_capacity,
                            std::size_t expected_element_size) {
    if (header.magic != segment_magic) {
        throw std::runtime_error("invalid shared memory segment magic");
    }
    if (header.version != segment_version) {
        throw std::runtime_error("unsupported shared memory segment version");
    }
    if (header.capacity != expected_capacity) {
        throw std::runtime_error("shared memory capacity mismatch");
    }
    if (header.element_size != expected_element_size) {
        throw std::runtime_error("shared memory element size mismatch");
    }
}

inline SegmentHeader make_header(std::size_t capacity, std::size_t element_size) {
    return SegmentHeader{
        .magic        = segment_magic,
        .version      = segment_version,
        .reserved     = 0,
        .capacity     = static_cast<std::uint32_t>(capacity),
        .element_size = static_cast<std::uint32_t>(element_size),
    };
}

} // namespace detail

template<ShmRingElement T, std::size_t Capacity>
class SpscRing {
public:
    static constexpr std::size_t capacity  = Capacity;
    static constexpr std::size_t mask      = Capacity - 1;
    static constexpr std::size_t elem_size = sizeof(T);

    static constexpr std::size_t segment_size() noexcept {
        return sizeof(detail::SegmentLayout<T, Capacity>);
    }

    static SpscRing attach(SharedMemory& memory, Role role) {
        if (memory.size() < segment_size()) {
            throw std::runtime_error("shared memory segment is too small");
        }

        auto* layout = static_cast<detail::SegmentLayout<T, Capacity>*>(memory.data());
        if (layout == nullptr) {
            throw std::runtime_error("shared memory mapping is null");
        }

        if (memory.is_owner() && role == Role::Producer) {
            std::memset(layout, 0, segment_size());
            layout->header = detail::make_header(Capacity, elem_size);
            layout->control.write_index.store(0, detail::k_relaxed);
            layout->control.read_index.store(0, detail::k_relaxed);
        } else {
            detail::validate_header(layout->header, Capacity, elem_size);
        }

        return SpscRing{layout, role};
    }

    [[nodiscard]] bool try_push(const T& value) noexcept {
        const auto write_index = layout_->control.write_index.load(detail::k_relaxed);
        const auto read_index  = layout_->control.read_index.load(detail::k_acquire);

        if (write_index - read_index >= Capacity) {
            return false;
        }

        layout_->buffer[write_index & mask] = value;
        layout_->control.write_index.store(write_index + 1, detail::k_release);
        return true;
    }

    [[nodiscard]] bool try_pop(T& out) noexcept {
        const auto read_index  = layout_->control.read_index.load(detail::k_relaxed);
        const auto write_index = layout_->control.write_index.load(detail::k_acquire);

        if (read_index >= write_index) {
            return false;
        }

        out = layout_->buffer[read_index & mask];
        layout_->control.read_index.store(read_index + 1, detail::k_release);
        return true;
    }

    [[nodiscard]] std::size_t size_approx() const noexcept {
        const auto write_index = layout_->control.write_index.load(detail::k_acquire);
        const auto read_index  = layout_->control.read_index.load(detail::k_acquire);
        return static_cast<std::size_t>(write_index - read_index);
    }

    [[nodiscard]] bool empty() const noexcept { return size_approx() == 0; }

    [[nodiscard]] bool full() const noexcept { return size_approx() >= Capacity; }

    [[nodiscard]] Role role() const noexcept { return role_; }

private:
    SpscRing(detail::SegmentLayout<T, Capacity>* layout, Role role)
        : layout_{layout}, role_{role} {}

    detail::SegmentLayout<T, Capacity>* layout_{nullptr};
    Role role_{Role::Producer};
};

} // namespace shmring