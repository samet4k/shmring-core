# shmring-core

C++20 header-only, lock-free **SPSC** (Single Producer, Single Consumer) shared-memory ring buffer for ultra-low-latency inter-process communication on the same machine.

No mutexes. No semaphores. Synchronization is handled exclusively through `std::atomic` indices and acquire/release memory ordering.

## Features

- Lock-free SPSC ring buffer with monotonic sequence indices
- Cache-line aligned control block (`alignas(64)`) to prevent false sharing
- Cross-platform shared memory abstraction
  - Linux: `shm_open` + `mmap`
  - Windows: `CreateFileMapping` + `MapViewOfFile`
- C++20 concepts (`ShmRingElement`) for trivially-copyable IPC-safe types
- Producer / Consumer examples with microsecond latency reporting

## Architecture

```mermaid
flowchart LR
    subgraph producer_proc [Producer Process]
        PApp[producer]
        PPush[try_push]
    end

    subgraph shm_seg [OS Shared Memory Segment]
        HDR[SegmentHeader]
        WI[write_index atomic]
        RI[read_index atomic]
        BUF[ring slots]
    end

    subgraph consumer_proc [Consumer Process]
        CApp[consumer]
        CPop[try_pop]
    end

    PApp --> PPush
    PPush --> WI
    PPush --> BUF
    CPop --> WI
    CPop --> RI
    CPop --> BUF
    CApp --> CPop
```

### Memory Layout

```mermaid
flowchart TB
    subgraph segment [Mapped Segment]
        HDR["SegmentHeader\nmagic version capacity elem_size"]
        WI["write_index\nalignas 64 — Producer writes"]
        RI["read_index\nalignas 64 — Consumer writes"]
        DATA["T slots x Capacity\npower-of-two capacity"]
    end

    HDR --> WI --> RI --> DATA
```

| Field | Owner writes | Peer reads | Purpose |
|-------|--------------|------------|---------|
| `write_index` | Producer | Consumer | Last published slot + 1 (monotonic) |
| `read_index` | Consumer | Producer | Last consumed slot + 1 (monotonic) |
| `buffer[i]` | Producer (slot) | Consumer (slot) | `i = index & (Capacity - 1)` |

### Queue State

- **Empty:** `write_index == read_index` (peer index loaded with `acquire`)
- **Full:** `write_index - read_index >= Capacity`
- **Slot index:** `index & (Capacity - 1)` (power-of-two bitmask)

Monotonic indices eliminate the classic empty/full ambiguity of modulo head/tail rings.

## Memory Barriers

```mermaid
sequenceDiagram
    participant P as Producer
    participant Slot as buffer slot
    participant WI as write_index
    participant RI as read_index
    participant C as Consumer

    P->>Slot: plain write data
    P->>WI: release store w+1
    Note over P,WI: prior slot writes are visible

    C->>WI: acquire load
    Note over C,WI: slot data is safe to read
    C->>Slot: plain read data
    C->>RI: release store r+1

    P->>RI: acquire load
    Note over P,RI: freed slot count is updated
```

| Operation | Memory order | Why |
|-----------|--------------|-----|
| Load own index | `relaxed` | Only the local process writes it |
| Load peer index | `acquire` | Synchronizes with peer `release` store |
| Store own index | `release` | Publishes prior slot writes to peer |
| Atomic lock-free | `is_always_lock_free` | Prevents kernel mutex fallback in shared memory |

## False Sharing

`write_index` and `read_index` live on separate 64-byte cache lines. Producer and consumer each write only their own index, so they never invalidate each other's cache lines during normal operation.

```
Cache line 0 [ write_index | padding... ]
Cache line 1 [ read_index  | padding... ]
Cache line 2+ [ ring buffer slots ...    ]
```

## Quick Start

### Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

### Run

Terminal 1 (Producer):

```bash
./build/examples/shmring_producer
```

Terminal 2 (Consumer):

```bash
./build/examples/shmring_consumer
```

On Windows with Visual Studio generators:

```powershell
cmake -S . -B build
cmake --build build --config Release
.\build\examples\Release\shmring_producer.exe
.\build\examples\Release\shmring_consumer.exe
```

Press `Ctrl+C` in either process to stop.

### Install

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix ./install
```

Use in your project:

```cmake
find_package(shmring-core CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE shmring::core)
```

## Latency Benchmark

The consumer measures **IPC latency only** for messages dequeued at queue depth `<= 1`, after a 100k-message warmup. This excludes ring-buffer backlog so the numbers reflect true producer-to-consumer transfer time.

Reports min / p50 / p99 / max in microseconds every 1,000,000 qualifying samples:

```
IPC latency (us) — 1000000 samples (queue depth <= 1)
  min  |# 0.82
  p50  |## 1.15
  p99  |#### 2.08
  max  |###### 4.47
```

Typical results on a modern desktop (Windows 11, same machine IPC):

```
IPC latency (us) — 1M samples, queue depth <= 1
  min  |# 0.8
  p50  |## 1.2
  p99  |#### 2.1
  max  |###### 4.5
```

Actual numbers depend on CPU, power state, core pinning, and system load.

## API Sketch

```cpp
#include <shmring/shmring.hpp>

struct alignas(8) Event {
    std::uint64_t id;
    std::uint64_t timestamp_ns;
};

using Ring = shmring::SpscRing<Event, 65536>;

auto memory = shmring::SharedMemory::create("shmring_demo", Ring::segment_size());
auto ring   = Ring::attach(memory, shmring::Role::Producer);

Event e{1, 0};
while (!ring.try_push(e)) { /* spin */ }
```

## Constraints

- **SPSC only:** one writer and one reader process
- **Trivial types:** `ShmRingElement` requires trivially copyable + standard layout
- **Binary agreement:** both processes must use the same `T` and `Capacity`
- **Power-of-two capacity:** enables bitmask indexing
- **No crash recovery:** a dead peer leaves the segment in an undefined state

## Platform Notes

- Linux links against `librt` for `shm_open`
- Windows names are normalized to `Local\<name>` unless already prefixed
- POSIX names are normalized to `/<name>` for `shm_open`

## Project Layout

```
include/shmring/
  shmring.hpp          # umbrella header
  concepts.hpp
  shared_memory.hpp
  spsc_ring.hpp
  detail/
    platform.hpp
    cache_line.hpp
    memory_order.hpp
examples/
  producer/main.cpp
  consumer/main.cpp
```

## License

MIT License — see [LICENSE](LICENSE).