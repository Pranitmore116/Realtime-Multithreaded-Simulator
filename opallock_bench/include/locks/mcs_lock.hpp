#pragma once

#include "locks/index_lock.hpp"

#include <atomic>
#include <mutex>

namespace opallock {

/// Genuine Mellor-Crummey & Scott (MCS) FIFO queue-based exclusive spinlock.
///
/// Threads enqueue a caller-owned cache-line-aligned McsQNode onto the atomic
/// `tail_` pointer and spin exclusively on their own `qnode.locked` flag,
/// preventing global coherence ping-pong under high exclusive contention.
///
/// Ownership rule: Each concurrent acquisition must supply its own independent
/// McsQNode whose lifetime spans from acquire through release.
class McsLock {
public:
    class McsGuard {
    public:
        McsGuard(McsLock& lock, McsQNode& qnode) noexcept;
        McsGuard(McsLock& lock, McsQNode& qnode, std::try_to_lock_t) noexcept;
        ~McsGuard();

        McsGuard(const McsGuard&) = delete;
        McsGuard& operator=(const McsGuard&) = delete;
        McsGuard(McsGuard&&) = delete;
        McsGuard& operator=(McsGuard&&) = delete;

        void unlock() noexcept;
        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        McsLock* lock_{nullptr};
        McsQNode* qnode_{nullptr};
        bool owns_lock_{false};
    };

    McsLock() noexcept = default;
    ~McsLock() = default;

    McsLock(const McsLock&) = delete;
    McsLock& operator=(const McsLock&) = delete;
    McsLock(McsLock&&) = delete;
    McsLock& operator=(McsLock&&) = delete;

    [[nodiscard]] static constexpr LockMode mode() noexcept {
        return LockMode::McsExclusive;
    }

    [[nodiscard]] static constexpr LockCapabilities capabilities() noexcept {
        return LockCapabilities{
            .mode = LockMode::McsExclusive,
            .provenance = LockProvenance::ConventionalBaseline,
            .supports_shared_reads = false,
            .supports_optimistic_reads = false,
            .supports_batched_updates = false,
            .uses_mcs_smo_queue = false,
            .status = ImplementationStatus::Implemented,
        };
    }

    [[nodiscard]] bool is_implemented() const noexcept {
        return true;
    }

    void lock(McsQNode& qnode) noexcept;
    [[nodiscard]] bool try_lock(McsQNode& qnode) noexcept;
    void unlock(McsQNode& qnode) noexcept;

    [[nodiscard]] bool is_contended() const noexcept {
        return tail_.load(std::memory_order_acquire) != nullptr;
    }

private:
    alignas(kCacheLineBytes) std::atomic<McsQNode*> tail_{nullptr};
};

static_assert(McsQueueLockable<McsLock>);

}  // namespace opallock
