#pragma once

#include "locks/index_lock.hpp"
#include "locks/mcs_lock.hpp"
#include "locks/update_batcher.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <shared_mutex>
#include <vector>

namespace opallock {

/// Per-call telemetry recorded by OpalHybridLock::submit_update_and_wait().
struct BatchFlushTelemetry {
    std::uint64_t queue_wait_ns{0};
    std::uint64_t processing_ns{0};
    std::size_t batch_size{0};
    bool formed_batch{false};
};

/// OPAL-inspired operation-aware hybrid synchronization primitive.
///
/// Inspired by "Opal: Operation-Aware Hybrid Locking for Modern In-Memory Indexes"
/// (VLDB 2026, RS3Lab), coordinating three distinct operation paths:
///   1. Read Path (Optimistic Version Validation):
///      `try_begin_read()` / `validate_read()` over an even/odd atomic version word,
///      with bounded retries and `FallbackReadGuard` (`shared_lock` on `data_gate_`).
///   2. Update Path (Lightweight Function-Pointer Batching):
///      Producers enqueue compact `UpdateBatchTask` descriptors into a bounded
///      lock-free MPSC `UpdateBatcher`; an elected combiner acquires `data_gate_`,
///      sets `version_` odd once for the batch, executes function pointers in FIFO
///      order, restores `version_` even, and wakes waiting synchronous callers.
///   3. Structural Modification Path (MCS Queue Locking):
///      `SmoGuard` acquires `smo_mcs_lock_` (FIFO `McsLock` via caller-owned
///      `McsQNode`), then `data_gate_` (`unique_lock`), bumps `version_` odd->even,
///      and hands off the MCS queue node on release.
///   - Non-splitting leaf inserts can use `NonSmoWriteGuard` (`data_gate_` only)
///     and escalate to `SmoGuard` only when a leaf split is actually required.
///
/// Deadlock-Freedom Lock Order:
///   - `smo_mcs_lock_` -> `data_gate_` (unique)
///   - `combiner_active_` -> `data_gate_` (unique)
///   - `data_gate_` is always a leaf in the lock-ordering DAG.
class OpalHybridLock {
public:
    /// Fallback shared-read guard used when optimistic retries are exhausted.
    class FallbackReadGuard {
    public:
        explicit FallbackReadGuard(const OpalHybridLock& lock);
        ~FallbackReadGuard();

        FallbackReadGuard(const FallbackReadGuard&) = delete;
        FallbackReadGuard& operator=(const FallbackReadGuard&) = delete;
        FallbackReadGuard(FallbackReadGuard&&) = delete;
        FallbackReadGuard& operator=(FallbackReadGuard&&) = delete;

        void unlock() noexcept;
        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        const OpalHybridLock* lock_{nullptr};
        bool owns_lock_{false};
    };

    /// Lightweight exclusive write guard for non-splitting leaf inserts that do
    /// not require acquiring the MCS structural modification queue.
    class NonSmoWriteGuard {
    public:
        explicit NonSmoWriteGuard(OpalHybridLock& lock);
        ~NonSmoWriteGuard();

        NonSmoWriteGuard(const NonSmoWriteGuard&) = delete;
        NonSmoWriteGuard& operator=(const NonSmoWriteGuard&) = delete;
        NonSmoWriteGuard(NonSmoWriteGuard&&) = delete;
        NonSmoWriteGuard& operator=(NonSmoWriteGuard&&) = delete;

        void unlock() noexcept;
        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        OpalHybridLock* lock_{nullptr};
        bool owns_lock_{false};
        std::uint64_t entry_version_{0};
    };

    /// Exclusive RAII guard for Structural Modification Operations (SMOs)
    /// backed by a caller-owned MCS queue node and optimistic version fencing.
    class SmoGuard {
    public:
        SmoGuard(OpalHybridLock& lock, McsQNode& qnode);
        ~SmoGuard();

        SmoGuard(const SmoGuard&) = delete;
        SmoGuard& operator=(const SmoGuard&) = delete;
        SmoGuard(SmoGuard&&) = delete;
        SmoGuard& operator=(SmoGuard&&) = delete;

        void unlock() noexcept;
        [[nodiscard]] bool owns_lock() const noexcept { return owns_lock_; }

    private:
        OpalHybridLock* lock_{nullptr};
        McsQNode* qnode_{nullptr};
        bool owns_lock_{false};
        std::uint64_t entry_version_{0};
    };

    explicit OpalHybridLock(
        BatcherConfig batch_config = {},
        void* default_node_payload = nullptr
    );
    ~OpalHybridLock();

    OpalHybridLock(const OpalHybridLock&) = delete;
    OpalHybridLock& operator=(const OpalHybridLock&) = delete;
    OpalHybridLock(OpalHybridLock&&) = delete;
    OpalHybridLock& operator=(OpalHybridLock&&) = delete;

    void set_default_payload(void* default_node_payload) noexcept {
        default_node_payload_ = default_node_payload;
    }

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
            .status = ImplementationStatus::Implemented,
        };
    }

    [[nodiscard]] bool is_implemented() const noexcept {
        return true;
    }

    // ------------------------------------------------------------------
    // Path 1: Optimistic Version-Based Reads
    // ------------------------------------------------------------------
    [[nodiscard]] std::optional<VersionToken> try_begin_read() const noexcept;
    [[nodiscard]] bool validate_read(VersionToken token) const noexcept;
    [[nodiscard]] std::uint64_t current_version() const noexcept;

    // ------------------------------------------------------------------
    // Path 2: Lightweight Function-Pointer-Based Update Batching
    // ------------------------------------------------------------------
    /// Non-blocking enqueue into bounded update ring (returns false if full, invalid, or shutdown).
    [[nodiscard]] bool try_submit_update(const UpdateBatchTask& task) noexcept;

    /// Flush ready queued updates up to `batch_limit` using combiner election.
    [[nodiscard]] std::size_t flush_pending_updates(std::size_t batch_limit);
    [[nodiscard]] std::size_t flush_pending_updates();

    /// Submit an update descriptor and block/combine until the batch containing it
    /// is committed and published (`version_` restored to even), guaranteeing linearizability.
    [[nodiscard]] bool submit_update_and_wait(
        const UpdateBatchTask& task,
        std::size_t batch_limit,
        std::uint32_t backpressure_spins = 0,
        BatchFlushTelemetry* telemetry_out = nullptr,
        bool measure_timing = false
    );

    void shutdown() noexcept;

    [[nodiscard]] std::size_t queue_depth() const noexcept { return batcher_.approximate_depth(); }
    [[nodiscard]] std::size_t queue_capacity() const noexcept { return batcher_.capacity(); }
    [[nodiscard]] bool is_shutdown() const noexcept { return batcher_.is_shutdown(); }

private:
    [[nodiscard]] std::size_t drain_under_data_gate_locked(
        std::size_t batch_limit,
        std::vector<BatchCompletion*>& completions_buf
    ) noexcept;

    void* default_node_payload_{nullptr};
    alignas(kCacheLineBytes) std::atomic<std::uint64_t> version_{0};
    alignas(kCacheLineBytes) McsLock smo_mcs_lock_{};
    alignas(kCacheLineBytes) mutable std::shared_mutex data_gate_{};
    UpdateBatcher batcher_;
};

static_assert(OperationAwareBatchLockable<OpalHybridLock>);

}  // namespace opallock
