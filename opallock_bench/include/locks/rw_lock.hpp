#pragma once

#include "locks/index_lock.hpp"

#include <mutex>
#include <shared_mutex>

namespace opallock {

/// Conventional pessimistic reader-writer lock baseline backed by std::shared_mutex.
///
/// SharedGuard permits concurrent readers while ExclusiveGuard enforces strict
/// single-writer mutual exclusion over the protected index partition.
class RwLock {
public:
    class SharedGuard {
    public:
        explicit SharedGuard(const RwLock& lock);
        SharedGuard(const RwLock& lock, std::try_to_lock_t) noexcept;
        ~SharedGuard();

        SharedGuard(const SharedGuard&) = delete;
        SharedGuard& operator=(const SharedGuard&) = delete;
        SharedGuard(SharedGuard&&) = delete;
        SharedGuard& operator=(SharedGuard&&) = delete;

        void unlock() noexcept;
        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        const RwLock* lock_{nullptr};
        bool owns_lock_{false};
    };

    class ExclusiveGuard {
    public:
        explicit ExclusiveGuard(RwLock& lock);
        ExclusiveGuard(RwLock& lock, std::try_to_lock_t) noexcept;
        ~ExclusiveGuard();

        ExclusiveGuard(const ExclusiveGuard&) = delete;
        ExclusiveGuard& operator=(const ExclusiveGuard&) = delete;
        ExclusiveGuard(ExclusiveGuard&&) = delete;
        ExclusiveGuard& operator=(ExclusiveGuard&&) = delete;

        void unlock() noexcept;
        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        RwLock* lock_{nullptr};
        bool owns_lock_{false};
    };

    RwLock() noexcept = default;
    ~RwLock() = default;

    RwLock(const RwLock&) = delete;
    RwLock& operator=(const RwLock&) = delete;
    RwLock(RwLock&&) = delete;
    RwLock& operator=(RwLock&&) = delete;

    [[nodiscard]] static constexpr LockMode mode() noexcept {
        return LockMode::PessimisticRW;
    }

    [[nodiscard]] static constexpr LockCapabilities capabilities() noexcept {
        return LockCapabilities{
            .mode = LockMode::PessimisticRW,
            .provenance = LockProvenance::ConventionalBaseline,
            .supports_shared_reads = true,
            .supports_optimistic_reads = false,
            .supports_batched_updates = false,
            .uses_mcs_smo_queue = false,
            .status = ImplementationStatus::Implemented,
        };
    }

    [[nodiscard]] bool is_implemented() const noexcept {
        return true;
    }

private:
    mutable std::shared_mutex mutex_{};
};

static_assert(SharedExclusiveLockable<RwLock>);

}  // namespace opallock
