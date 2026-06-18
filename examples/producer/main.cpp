#include <shmring/shmring.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <csignal>
#include <iostream>
#include <thread>

namespace {

struct alignas(8) Message {
    std::uint64_t sequence{0};
    std::uint64_t timestamp_ns{0};
};

static_assert(shmring::ShmRingElement<Message>);

constexpr std::size_t kCapacity = SHMRING_CAPACITY;
using Ring = shmring::SpscRing<Message, kCapacity>;

std::atomic<bool> g_running{true};

void on_signal(int) { g_running.store(false, std::memory_order_relaxed); }

[[nodiscard]] std::uint64_t now_ns() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

} // namespace

int main() {
    std::signal(SIGINT, on_signal);
#if defined(_WIN32)
    std::signal(SIGTERM, on_signal);
#endif

    try {
        auto memory = shmring::SharedMemory::create(SHMRING_DEMO_NAME, Ring::segment_size());
        auto ring   = Ring::attach(memory, shmring::Role::Producer);

        std::cout << "Producer started. segment='" << SHMRING_DEMO_NAME
                  << "' capacity=" << kCapacity << '\n';

        std::uint64_t sequence = 0;
        std::uint64_t published = 0;

        while (g_running.load(std::memory_order_relaxed)) {
            const Message message{sequence, now_ns()};

            if (ring.try_push(message)) {
                ++sequence;
                ++published;
            } else {
                std::this_thread::yield();
            }
        }

        std::cout << "Producer stopped. published=" << published << '\n';
    } catch (const std::exception& ex) {
        std::cerr << "Producer error: " << ex.what() << '\n';
        return 1;
    }

    return 0;
}