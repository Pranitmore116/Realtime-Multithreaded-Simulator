#pragma once

#include "locks/index_lock.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace opallock {

enum class BatchSubmitStatus : std::uint8_t {
    Enqueued = 0,
    Full = 1,
    Shutdown = 2,
    InvalidTask = 3,
};

struct BatcherConfig {
    std::size_t capacity{64};
    std::size_t max_batch_size{32};
};

/// Stack-owned completion signal for synchronous callers awaiting batch commit.
/// Written once by the combiner AFTER the version word transitions back to even.
struct BatchCompletion {
    std::atomic<bool> done{false};
    std::atomic<bool> cancelled{false};
};

/// Bounded lock-free MPSC ring buffer with single-combiner FIFO drain.
///
/// Protocol & Memory Ordering:
///   - Producers claim a monotonically increasing ticket via CAS on `enqueue_pos_`
///     and inspect `slot.seq == pos` (acquire). Once claimed, the producer writes
///     `task` and `completion` exclusively and publishes `slot.seq = pos + 1` (release).
///   - Only the single elected combiner (`combiner_active_.exchange(true, acq_rel)`)
///     reads `dequeue_pos_`, drains consecutive ready slots (`slot.seq == dequeue_pos_ + 1`,
///     acquire), executes function pointers in strict FIFO order, and recycles slots
///     with `slot.seq = dequeue_pos_ + capacity` (release).
///   - Bounded capacity prevents unbounded queuing; saturation returns `Full`.
class UpdateBatcher {
public:
    explicit UpdateBatcher(BatcherConfig config = {});
    ~UpdateBatcher();

    UpdateBatcher(const UpdateBatcher&) = delete;
    UpdateBatcher& operator=(const UpdateBatcher&) = delete;
    UpdateBatcher(UpdateBatcher&&) = delete;
    UpdateBatcher& operator=(UpdateBatcher&&) = delete;

    [[nodiscard]] BatchSubmitStatus try_enqueue(
        const UpdateBatchTask& task,
        BatchCompletion* completion = nullptr
    ) noexcept;

    [[nodiscard]] bool try_become_combiner() noexcept;
    void release_combiner() noexcept;

    /// Check whether the next FIFO slot is ready to drain (caller must hold combiner role).
    [[nodiscard]] bool has_ready_task() const noexcept;

    /// Drain up to `batch_limit` ready tasks in strict FIFO order, invoking
    /// `task.apply_fn(default_node_payload, task.context)` for each.
    /// Collected completion pointers are appended to `completions_out` so the
    /// caller can publish the even version before waking synchronous waiters.
    [[nodiscard]] std::size_t drain_ready_tasks(
        void* default_node_payload,
        std::size_t batch_limit,
        std::vector<BatchCompletion*>& completions_out
    ) noexcept;

    static void notify_completions(
        std::span<BatchCompletion* const> completions,
        bool cancelled
    ) noexcept;

    /// Prevent new submissions and mark shutdown state.
    void begin_shutdown() noexcept;

    /// Drain-cancel any queued tasks during shutdown (caller must hold combiner role).
    [[nodiscard]] std::size_t cancel_pending_on_shutdown() noexcept;

    [[nodiscard]] bool is_shutdown() const noexcept {
        return shutdown_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t default_batch_limit() const noexcept { return max_batch_size_; }
    [[nodiscard]] std::size_t approximate_depth() const noexcept;

private:
    struct alignas(kCacheLineBytes) Slot {
        std::atomic<std::uint64_t> seq{0};
        UpdateBatchTask task{};
        BatchCompletion* completion{nullptr};
    };

    std::size_t capacity_{64};
    std::size_t max_batch_size_{32};
    std::unique_ptr<Slot[]> slots_;

    alignas(kCacheLineBytes) std::atomic<std::uint64_t> enqueue_pos_{0};
    alignas(kCacheLineBytes) std::atomic<std::uint64_t> drained_pos_{0};
    std::uint64_t dequeue_pos_{0};
    alignas(kCacheLineBytes) std::atomic<bool> combiner_active_{false};
    alignas(kCacheLineBytes) std::atomic<bool> shutdown_{false};
};

}  // namespace opallock
