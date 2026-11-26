#pragma once

#include "locks/index_lock.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <shared_mutex>

namespace opallock {

/// Safe optimistic version-based lock baseline (even = quiescent, odd = write in progress).
///
/// Memory-model & data-race-freedom design:
///   - A naive seqlock reading/writing non-atomic C++ fields is Undefined Behavior.
///   - Writers serialize on `fallback_mutex_`, bump `version_` to odd with a release
///     store + seq_cst fence before mutating std::atomic B+ Tree node fields
///     (`memory_order_release`), and publish the next even version (`memory_order_release`).
///   - Optimistic readers call try_begin_read() (`memory_order_acquire`), read only
///     std::atomic fields (`memory_order_acquire`) within a stable node arena, and
///     validate with validate_read() (`memory_order_acquire`) before trusting results.
///   - If retries exceed the configured retry limit, FallbackReadGuard acquires a
///     shared lock on `fallback_mutex_` to guarantee starvation-free progress.
///
/// Trade-offs:
///   - Fast-path reads perform zero writes to shared lock state.
///   - Atomic node payloads and stable node retention avoid C++20 data races and
///     premature reclamation UB, at the cost of per-field atomic ordering constraints
///     and deferred node reclamation until partition teardown.
class VersionedLock {
public:
    class WriteGuard {
    public:
        explicit WriteGuard(VersionedLock& lock);
        WriteGuard(VersionedLock& lock, std::try_to_lock_t) noexcept;
        ~WriteGuard();

        WriteGuard(const WriteGuard&) = delete;
        WriteGuard& operator=(const WriteGuard&) = delete;
        WriteGuard(WriteGuard&&) = delete;
        WriteGuard& operator=(WriteGuard&&) = delete;

        void unlock() noexcept;
        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        VersionedLock* lock_{nullptr};
        bool owns_lock_{false};
        std::uint64_t entry_version_{0};
    };

    class FallbackReadGuard {
    public:
        explicit FallbackReadGuard(const VersionedLock& lock);
        ~FallbackReadGuard();

        FallbackReadGuard(const FallbackReadGuard&) = delete;
        FallbackReadGuard& operator=(const FallbackReadGuard&) = delete;
        FallbackReadGuard(FallbackReadGuard&&) = delete;
        FallbackReadGuard& operator=(FallbackReadGuard&&) = delete;

        void unlock() noexcept;
        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        const VersionedLock* lock_{nullptr};
        bool owns_lock_{false};
    };

    VersionedLock() noexcept = default;
    ~VersionedLock() = default;

    VersionedLock(const VersionedLock&) = delete;
    VersionedLock& operator=(const VersionedLock&) = delete;
    VersionedLock(VersionedLock&&) = delete;
    VersionedLock& operator=(VersionedLock&&) = delete;

    [[nodiscard]] static constexpr LockMode mode() noexcept {
        return LockMode::OptimisticVersion;
    }

    [[nodiscard]] static constexpr LockCapabilities capabilities() noexcept {
        return LockCapabilities{
            .mode = LockMode::OptimisticVersion,
            .provenance = LockProvenance::ConventionalBaseline,
            .supports_shared_reads = false,
            .supports_optimistic_reads = true,
            .supports_batched_updates = false,
            .uses_mcs_smo_queue = false,
            .status = ImplementationStatus::Implemented,
        };
    }

    [[nodiscard]] bool is_implemented() const noexcept {
        return true;
    }

    [[nodiscard]] std::optional<VersionToken> try_begin_read() const noexcept;
    [[nodiscard]] bool validate_read(VersionToken token) const noexcept;
    [[nodiscard]] std::uint64_t current_version() const noexcept;

private:
    alignas(kCacheLineBytes) std::atomic<std::uint64_t> version_{0};
    alignas(kCacheLineBytes) mutable std::shared_mutex fallback_mutex_{};
};

static_assert(OptimisticVersionLockable<VersionedLock>);

}  // namespace opallock
