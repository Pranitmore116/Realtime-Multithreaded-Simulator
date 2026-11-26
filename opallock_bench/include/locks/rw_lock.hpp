#pragma once

#include "locks/index_lock.hpp"

#include <stdexcept>

namespace opallock {

/// Conventional pessimistic reader-writer lock baseline.
///
/// Phase 1 Status: Interface stub only. Synchronization mechanics will be
/// implemented in Phase 2. Attempting to construct a guard in Phase 1 throws
/// std::logic_error rather than silently succeeding without mutual exclusion.
class RwLock {
public:
    class SharedGuard {
    public:
        explicit SharedGuard(const RwLock& lock) : lock_(&lock) {
            if (!lock_->is_implemented()) {
                throw std::logic_error("RwLock::SharedGuard is not implemented in Phase 1 foundation");
            }
            // TODO(Phase 2): Acquire shared reader ownership on lock_.
            owns_lock_ = true;
        }

        ~SharedGuard() {
            if (owns_lock_ && lock_ != nullptr) {
                unlock();
            }
        }

        SharedGuard(const SharedGuard&) = delete;
        SharedGuard& operator=(const SharedGuard&) = delete;
        SharedGuard(SharedGuard&&) = delete;
        SharedGuard& operator=(SharedGuard&&) = delete;

        void unlock() noexcept {
            if (owns_lock_ && lock_ != nullptr) {
                // TODO(Phase 2): Release shared reader ownership on lock_.
                owns_lock_ = false;
            }
        }

        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        const RwLock* lock_{nullptr};
        bool owns_lock_{false};
    };

    class ExclusiveGuard {
    public:
        explicit ExclusiveGuard(RwLock& lock) : lock_(&lock) {
            if (!lock_->is_implemented()) {
                throw std::logic_error("RwLock::ExclusiveGuard is not implemented in Phase 1 foundation");
            }
            // TODO(Phase 2): Acquire exclusive writer ownership on lock_.
            owns_lock_ = true;
        }

        ~ExclusiveGuard() {
            if (owns_lock_ && lock_ != nullptr) {
                unlock();
            }
        }

        ExclusiveGuard(const ExclusiveGuard&) = delete;
        ExclusiveGuard& operator=(const ExclusiveGuard&) = delete;
        ExclusiveGuard(ExclusiveGuard&&) = delete;
        ExclusiveGuard& operator=(ExclusiveGuard&&) = delete;

        void unlock() noexcept {
            if (owns_lock_ && lock_ != nullptr) {
                // TODO(Phase 2): Release exclusive writer ownership on lock_.
                owns_lock_ = false;
            }
        }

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
            .status = ImplementationStatus::StubOnly,
        };
    }

    [[nodiscard]] bool is_implemented() const noexcept {
        return false;
    }

private:
    // TODO(Phase 2): Add reader count / writer-pending atomic state or shared latch.
};

static_assert(SharedExclusiveLockable<RwLock>);

}  // namespace opallock
