#include <shmring/shmring.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <csignal>
#include <iostream>
#include <thread>
#include <vector>

namespace {

struct alignas(8) Message {
    std::uint64_t sequence{0};
    std::uint64_t timestamp_ns{0};
};

static_assert(shmring::ShmRingElement<Message>);

constexpr std::size_t kCapacity = SHMRING_CAPACITY;
using Ring = shmring::SpscRing<Message, kCapacity>;

constexpr std::uint64_t kReportInterval   = 1'000'000;
constexpr std::uint64_t kWarmupMessages   = 100'000;
constexpr std::size_t   kMaxQueueDepth    = 1;
constexpr int           kOpenRetryMs      = 100;

std::atomic<bool> g_running{true};

void on_signal(int) { g_running.store(false, std::memory_order_relaxed); }

[[nodiscard]] std::uint64_t now_ns() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

[[nodiscard]] double to_microseconds(std::uint64_t nanoseconds) {
    return static_cast<double>(nanoseconds) / 1'000.0;
}

void print_latency_report(const std::vector<double>& samples) {
    if (samples.empty()) {
        return;
    }

    auto sorted = samples;
    std::sort(sorted.begin(), sorted.end());

    const double min_us = sorted.front();
    const double max_us = sorted.back();
    const double p50_us = sorted[sorted.size() / 2];
    const double p99_us = sorted[static_cast<std::size_t>(
        std::min<double>(sorted.size() - 1, std::floor(sorted.size() * 0.99)))];

    const auto bar = [](double value, double scale) {
        const int width = static_cast<int>(std::clamp(value / scale * 20.0, 1.0, 20.0));
        return std::string(static_cast<std::size_t>(width), '#');
    };

    const double scale = std::max(max_us, 1.0);

    std::cout << "\nIPC latency (us) — " << samples.size()
              << " samples (queue depth <= " << kMaxQueueDepth << ")\n";
    std::cout << "  min  |" << bar(min_us, scale) << ' ' << min_us << '\n';
    std::cout << "  p50  |" << bar(p50_us, scale) << ' ' << p50_us << '\n';
    std::cout << "  p99  |" << bar(p99_us, scale) << ' ' << p99_us << '\n';
    std::cout << "  max  |" << bar(max_us, scale) << ' ' << max_us << '\n';
}

shmring::SharedMemory open_with_retry() {
    while (g_running.load(std::memory_order_relaxed)) {
        try {
            return shmring::SharedMemory::open(SHMRING_DEMO_NAME, Ring::segment_size());
        } catch (const std::exception&) {
            std::this_thread::sleep_for(std::chrono::milliseconds(kOpenRetryMs));
        }
    }
    throw std::runtime_error("consumer shutdown before shared memory became available");
}

} // namespace

int main() {
    std::signal(SIGINT, on_signal);
#if defined(_WIN32)
    std::signal(SIGTERM, on_signal);
#endif

    try {
        std::cout << "Consumer waiting for segment='" << SHMRING_DEMO_NAME << "'...\n";
        auto memory = open_with_retry();
        auto ring   = Ring::attach(memory, shmring::Role::Consumer);

        std::cout << "Consumer started. capacity=" << kCapacity << '\n';

        std::uint64_t expected_sequence = 0;
        std::uint64_t consumed          = 0;
        std::uint64_t sampled           = 0;
        std::vector<double> latency_samples;
        latency_samples.reserve(static_cast<std::size_t>(kReportInterval));

        while (g_running.load(std::memory_order_relaxed)) {
            const auto queue_depth = ring.size_approx();
            if (queue_depth == 0) {
                std::this_thread::yield();
                continue;
            }

            Message message{};
            if (!ring.try_pop(message)) {
                std::this_thread::yield();
                continue;
            }

            if (message.sequence != expected_sequence) {
                std::cerr << "Sequence gap: expected=" << expected_sequence
                          << " got=" << message.sequence << '\n';
                expected_sequence = message.sequence;
            }

            ++expected_sequence;
            ++consumed;

            const bool past_warmup   = consumed > kWarmupMessages;
            const bool low_queue_age = queue_depth <= kMaxQueueDepth;
            if (past_warmup && low_queue_age) {
                const auto latency_ns = now_ns() - message.timestamp_ns;
                if (latency_ns > 0) {
                    latency_samples.push_back(to_microseconds(latency_ns));
                    ++sampled;
                }
            }

            if (latency_samples.size() >= kReportInterval) {
                print_latency_report(latency_samples);
                latency_samples.clear();
            }
        }

        if (!latency_samples.empty()) {
            print_latency_report(latency_samples);
        }

        std::cout << "Consumer stopped. consumed=" << consumed
                  << " latency_samples=" << sampled << '\n';
    } catch (const std::exception& ex) {
        std::cerr << "Consumer error: " << ex.what() << '\n';
        return 1;
    }

    return 0;
}