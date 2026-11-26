#pragma once

#include "locks/index_lock.hpp"

#include <atomic>
#include <cstddef>
#include <optional>
#include <stdexcept>

namespace opallock {

/// OPAL-inspired operation-aware hybrid synchronization primitive.
///
/// Inspired by "Opal: Operation-Aware Hybrid Locking for Modern In-Memory Indexes"
/// (VLDB 2026, RS3Lab). Unlike a coarse adaptive controller that switches between
/// homogeneous RW/mutex locks, this design explicitly differentiates three
/// operation classes on the same node/latch abstraction:
///   1. Read-only lookups (GET / RANGE_SCAN): optimistic version-based validation
///      via try_begin_read() / validate_read().
///   2. Non-structural updates (in-place UPDATE / non-splitting INSERT): lightweight
///      function-pointer-based update batching via try_submit_update() and
///      flush_pending_updates().
///   3. Structural Modification Operations (SMOs such as splits/merges): FIFO
///      exclusive MCS queue ownership via SmoGuard paired with version fencing.
///
/// Phase 1 Status: Interface stub only. Do not claim paper reproduction until
/// full mechanisms and concurrent invariants are implemented and verified.
class OpalHybridLock {
public:
    /// Exclusive RAII guard for Structural Modification Operations (SMOs)
    /// backed by a caller-owned MCS queue node and optimistic version fencing.
    class SmoGuard {
    public:
        SmoGuard(OpalHybridLock& lock, McsQNode& qnode) : lock_(&lock), qnode_(&qnode) {
            if (!lock_->is_implemented()) {
                throw std::logic_error("OpalHybridLock::SmoGuard is not implemented in Phase 1 foundation");
            }
            // TODO(Phase 3): Enqueue on MCS SMO queue, drain pending update batch,
            // and advance version word to odd before modifying structure.
            owns_lock_ = true;
        }

        ~SmoGuard() {
            if (owns_lock_ && lock_ != nullptr && qnode_ != nullptr) {
                unlock();
            }
        }

        SmoGuard(const SmoGuard&) = delete;
        SmoGuard& operator=(const SmoGuard&) = delete;
        SmoGuard(SmoGuard&&) = delete;
        SmoGuard& operator=(SmoGuard&&) = delete;

        void unlock() noexcept {
            if (owns_lock_ && lock_ != nullptr && qnode_ != nullptr) {
                // TODO(Phase 3): Advance version to even and pass MCS token to successor.
                owns_lock_ = false;
            }
        }

        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        OpalHybridLock* lock_{nullptr};
        McsQNode* qnode_{nullptr};
        bool owns_lock_{false};
    };

    OpalHybridLock() noexcept = default;
    ~OpalHybridLock() = default;

    OpalHybridLock(const OpalHybridLock&) = delete;
    OpalHybridLock& operator=(const OpalHybridLock&) = delete;
    OpalHybridLock(OpalHybridLock&&) = delete;
    OpalHybridLock& operator=(OpalHybridLock&&) = delete;

    [[nodiscard]] static constexpr LockMode mode() noexcept {
        return LockMode::OpalHybrid;
    }

    [[nodiscard]] static constexpr LockCapabilities capabilities() noexcept {
        return LockCapabilities{
            .mode = LockMode::OpalHybrid,
            .provenance = LockProvenance::OpalInspiredMechanism,
            .supports_shared_reads = false,
            .supports_optimistic_reads = true,
            .supports_batched_updates = true,
            .uses_mcs_smo_queue = true,
            .status = ImplementationStatus::StubOnly,
        };
    }

    [[nodiscard]] bool is_implemented() const noexcept {
        return false;
    }

    /// Path 1 (Read-only lookups): sample quiescent version token without mutating shared state.
    [[nodiscard]] std::optional<VersionToken> try_begin_read() const noexcept {
        // TODO(Phase 3): Read optimistic version word; fail if SMO/batch commit is active.
        return std::nullopt;
    }

    /// Path 1 (Read-only lookups): verify no concurrent update batch or SMO invalidated the read.
    [[nodiscard]] bool validate_read(VersionToken token) const noexcept {
        // TODO(Phase 3): Fence and re-read version word; validate token match.
        (void)token;
        return false;
    }

    /// Path 2 (Non-structural updates): submit a compact function-pointer task for batched execution.
    [[nodiscard]] bool try_submit_update(const UpdateBatchTask& task) noexcept {
        // TODO(Phase 3): Enqueue task into bounded per-node batch buffer and flush when combiner wins.
        (void)task;
        return false;
    }

    /// Path 2 (Combiner drain): apply queued function-pointer updates under version protection.
    [[nodiscard]] std::size_t flush_pending_updates() noexcept {
        // TODO(Phase 3): Drain and execute batched update tasks while bumping version around commit.
        return 0;
    }

private:
    std::atomic<std::uint64_t> version_{0};
    std::atomic<McsQNode*> smo_tail_{nullptr};
    // TODO(Phase 3): Add bounded lock-free/combining batch descriptor queue state.
};

static_assert(OperationAwareBatchLockable<OpalHybridLock>);

}  // namespace opallock
