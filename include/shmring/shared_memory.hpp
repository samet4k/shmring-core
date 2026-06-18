#pragma once

#include "detail/platform.hpp"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <fcntl.h>
#  include <sys/mman.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

namespace shmring::detail {

inline std::string normalize_name(std::string_view name) {
    if (name.empty()) {
        throw std::invalid_argument("shared memory name must not be empty");
    }

#if defined(_WIN32)
    std::string normalized{name};
    if (normalized.rfind("Local\\", 0) != 0 && normalized.rfind("Global\\", 0) != 0) {
        normalized.insert(0, "Local\\");
    }
    return normalized;
#else
    std::string normalized{name};
    if (normalized.front() != '/') {
        normalized.insert(normalized.begin(), '/');
    }
    return normalized;
#endif
}

#if defined(_WIN32)

struct PlatformMapping {
    HANDLE file_mapping{nullptr};
    void*  view{nullptr};
    std::size_t size{0};
    bool owner{false};

    PlatformMapping() = default;

    PlatformMapping(HANDLE mapping, void* mapped, std::size_t bytes, bool is_owner)
        : file_mapping{mapping}, view{mapped}, size{bytes}, owner{is_owner} {}

    PlatformMapping(PlatformMapping&& other) noexcept
        : file_mapping{std::exchange(other.file_mapping, nullptr)},
          view{std::exchange(other.view, nullptr)},
          size{other.size},
          owner{other.owner} {}

    PlatformMapping& operator=(PlatformMapping&& other) noexcept {
        if (this != &other) {
            unmap();
            file_mapping = std::exchange(other.file_mapping, nullptr);
            view         = std::exchange(other.view, nullptr);
            size         = other.size;
            owner        = other.owner;
        }
        return *this;
    }

    PlatformMapping(const PlatformMapping&)            = delete;
    PlatformMapping& operator=(const PlatformMapping&) = delete;

    ~PlatformMapping() { unmap(); }

    static PlatformMapping create(std::string_view name, std::size_t size) {
        const auto normalized = normalize_name(name);

        HANDLE mapping = CreateFileMappingA(
            INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
            static_cast<DWORD>(size), normalized.c_str());
        if (mapping == nullptr) {
            throw std::runtime_error("CreateFileMapping failed");
        }

        const bool created = GetLastError() != ERROR_ALREADY_EXISTS;

        void* view = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, size);
        if (view == nullptr) {
            CloseHandle(mapping);
            throw std::runtime_error("MapViewOfFile failed");
        }

        return PlatformMapping{mapping, view, size, created};
    }

    static PlatformMapping open(std::string_view name, std::size_t size) {
        const auto normalized = normalize_name(name);

        HANDLE mapping = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, normalized.c_str());
        if (mapping == nullptr) {
            throw std::runtime_error("OpenFileMapping failed");
        }

        void* view = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, size);
        if (view == nullptr) {
            CloseHandle(mapping);
            throw std::runtime_error("MapViewOfFile failed");
        }

        return PlatformMapping{mapping, view, size, false};
    }

    void unmap() noexcept {
        if (view != nullptr) {
            UnmapViewOfFile(view);
            view = nullptr;
        }
        if (file_mapping != nullptr) {
            CloseHandle(file_mapping);
            file_mapping = nullptr;
        }
    }
};

#else

struct PlatformMapping {
    int         fd{-1};
    void*       view{MAP_FAILED};
    std::size_t size{0};
    bool        owner{false};
    std::string name{};

    PlatformMapping() = default;

    PlatformMapping(int descriptor, void* mapped, std::size_t bytes, bool is_owner,
                    std::string segment_name)
        : fd{descriptor},
          view{mapped},
          size{bytes},
          owner{is_owner},
          name{std::move(segment_name)} {}

    PlatformMapping(PlatformMapping&& other) noexcept
        : fd{std::exchange(other.fd, -1)},
          view{std::exchange(other.view, MAP_FAILED)},
          size{other.size},
          owner{other.owner},
          name{std::move(other.name)} {}

    PlatformMapping& operator=(PlatformMapping&& other) noexcept {
        if (this != &other) {
            unmap();
            fd    = std::exchange(other.fd, -1);
            view  = std::exchange(other.view, MAP_FAILED);
            size  = other.size;
            owner = other.owner;
            name  = std::move(other.name);
        }
        return *this;
    }

    PlatformMapping(const PlatformMapping&)            = delete;
    PlatformMapping& operator=(const PlatformMapping&) = delete;

    ~PlatformMapping() { unmap(); }

    static PlatformMapping create(std::string_view segment_name, std::size_t size) {
        const auto normalized = normalize_name(segment_name);

        shm_unlink(normalized.c_str());

        const int fd = shm_open(normalized.c_str(), O_CREAT | O_RDWR, 0600);
        if (fd < 0) {
            throw std::runtime_error("shm_open(create) failed");
        }

        if (ftruncate(fd, static_cast<off_t>(size)) != 0) {
            close(fd);
            shm_unlink(normalized.c_str());
            throw std::runtime_error("ftruncate failed");
        }

        void* mapped =
            mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (mapped == MAP_FAILED) {
            close(fd);
            shm_unlink(normalized.c_str());
            throw std::runtime_error("mmap failed");
        }

        return PlatformMapping{fd, mapped, size, true, normalized};
    }

    static PlatformMapping open(std::string_view segment_name, std::size_t size) {
        const auto normalized = normalize_name(segment_name);

        const int fd = shm_open(normalized.c_str(), O_RDWR, 0600);
        if (fd < 0) {
            throw std::runtime_error("shm_open(open) failed");
        }

        void* mapped =
            mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (mapped == MAP_FAILED) {
            close(fd);
            throw std::runtime_error("mmap failed");
        }

        return PlatformMapping{fd, mapped, size, false, normalized};
    }

    void unmap() noexcept {
        if (view != nullptr && view != MAP_FAILED) {
            munmap(view, size);
            view = MAP_FAILED;
        }
        if (fd >= 0) {
            close(fd);
            fd = -1;
        }
        if (owner && !name.empty()) {
            shm_unlink(name.c_str());
            name.clear();
        }
    }
};

#endif

} // namespace shmring::detail

namespace shmring {

class SharedMemory {
public:
    static SharedMemory create(std::string_view name, std::size_t size) {
        return SharedMemory{detail::PlatformMapping::create(name, size)};
    }

    static SharedMemory open(std::string_view name, std::size_t size) {
        return SharedMemory{detail::PlatformMapping::open(name, size)};
    }

    SharedMemory(SharedMemory&&) noexcept            = default;
    SharedMemory& operator=(SharedMemory&&) noexcept = default;

    SharedMemory(const SharedMemory&)            = delete;
    SharedMemory& operator=(const SharedMemory&) = delete;

    [[nodiscard]] void* data() const noexcept { return mapping_.view; }

    [[nodiscard]] std::size_t size() const noexcept { return mapping_.size; }

    [[nodiscard]] bool is_owner() const noexcept { return mapping_.owner; }

private:
    explicit SharedMemory(detail::PlatformMapping mapping)
        : mapping_{std::move(mapping)} {}

    detail::PlatformMapping mapping_;
};

} // namespace shmring