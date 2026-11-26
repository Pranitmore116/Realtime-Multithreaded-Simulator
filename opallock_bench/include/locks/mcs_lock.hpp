#pragma once

#include "locks/index_lock.hpp"

#include <atomic>
#include <stdexcept>

namespace opallock {

/// Conventional exclusive queue-based spinlock using the Mellor-Crummey & Scott (MCS) algorithm.
///
/// Threads enqueue a caller-owned McsQNode onto the shared atomic tail pointer and
/// spin locally on McsQNode::locked, eliminating cross-core cache-line ping-pong
/// under heavy exclusive contention.
///
/// Phase 1 Status: Interface stub only.
class McsLock {
public:
    class McsGuard {
    public:
        McsGuard(McsLock& lock, McsQNode& qnode) : lock_(&lock), qnode_(&qnode) {
            if (!lock_->is_implemented()) {
                throw std::logic_error("McsLock::McsGuard is not implemented in Phase 1 foundation");
            }
            // TODO(Phase 2): Initialize qnode_, exchange tail_, and spin on qnode_->locked if needed.
            owns_lock_ = true;
        }

        ~McsGuard() {
            if (owns_lock_ && lock_ != nullptr && qnode_ != nullptr) {
                unlock();
            }
        }

        McsGuard(const McsGuard&) = delete;
        McsGuard& operator=(const McsGuard&) = delete;
        McsGuard(McsGuard&&) = delete;
        McsGuard& operator=(McsGuard&&) = delete;

        void unlock() noexcept {
            if (owns_lock_ && lock_ != nullptr && qnode_ != nullptr) {
                // TODO(Phase 2): Hand off ownership to qnode_->next or CAS tail_ to nullptr.
                owns_lock_ = false;
            }
        }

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
            .status = ImplementationStatus::StubOnly,
        };
    }

    [[nodiscard]] bool is_implemented() const noexcept {
        return false;
    }

private:
    std::atomic<McsQNode*> tail_{nullptr};
};

static_assert(McsQueueLockable<McsLock>);

}  // namespace opallock
