#include "locks/update_batcher.hpp"

#include <algorithm>

namespace opallock {

UpdateBatcher::UpdateBatcher(BatcherConfig config)
    : capacity_(std::max<std::size_t>(1, config.capacity)),
      max_batch_size_(std::clamp<std::size_t>(config.max_batch_size, 1, capacity_)),
      slots_(std::make_unique<Slot[]>(capacity_)) {
    for (std::size_t i = 0; i < capacity_; ++i) {
        slots_[i].seq.store(static_cast<std::uint64_t>(i), std::memory_order_relaxed);
    }
}

UpdateBatcher::~UpdateBatcher() {
    begin_shutdown();
    if (try_become_combiner()) {
        (void)cancel_pending_on_shutdown();
        release_combiner();
    }
}

BatchSubmitStatus UpdateBatcher::try_enqueue(
    const UpdateBatchTask& task,
    BatchCompletion* completion
) noexcept {
    if (!task.is_well_formed()) {
        return BatchSubmitStatus::InvalidTask;
    }
    if (shutdown_.load(std::memory_order_acquire)) {
        return BatchSubmitStatus::Shutdown;
    }

    std::uint64_t pos = enqueue_pos_.load(std::memory_order_relaxed);
    for (;;) {
        if (shutdown_.load(std::memory_order_acquire)) {
            return BatchSubmitStatus::Shutdown;
        }
        Slot& slot = slots_[static_cast<std::size_t>(pos % capacity_)];
        const std::uint64_t seq = slot.seq.load(std::memory_order_acquire);
        const std::int64_t diff = static_cast<std::int64_t>(seq) - static_cast<std::int64_t>(pos);

        if (diff == 0) {
            if (enqueue_pos_.compare_exchange_weak(
                    pos, pos + 1,
                    std::memory_order_relaxed,
                    std::memory_order_relaxed)) {
                slot.task = task;
                slot.completion = completion;
                slot.seq.store(pos + 1, std::memory_order_release);
                return BatchSubmitStatus::Enqueued;
            }
        } else if (diff < 0) {
            return BatchSubmitStatus::Full;
        } else {
            pos = enqueue_pos_.load(std::memory_order_relaxed);
        }
    }
}

bool UpdateBatcher::try_become_combiner() noexcept {
    if (combiner_active_.load(std::memory_order_relaxed)) {
        return false;
    }
    return !combiner_active_.exchange(true, std::memory_order_acq_rel);
}

void UpdateBatcher::release_combiner() noexcept {
    combiner_active_.store(false, std::memory_order_release);
}

bool UpdateBatcher::has_ready_task() const noexcept {
    const Slot& slot = slots_[static_cast<std::size_t>(dequeue_pos_ % capacity_)];
    return slot.seq.load(std::memory_order_acquire) == (dequeue_pos_ + 1);
}

std::size_t UpdateBatcher::drain_ready_tasks(
    void* default_node_payload,
    std::size_t batch_limit,
    std::vector<BatchCompletion*>& completions_out
) noexcept {
    const std::size_t limit = std::clamp<std::size_t>(batch_limit, 1, capacity_);
    std::size_t processed = 0;

    while (processed < limit) {
        Slot& slot = slots_[static_cast<std::size_t>(dequeue_pos_ % capacity_)];
        const std::uint64_t seq = slot.seq.load(std::memory_order_acquire);
        const std::int64_t diff =
            static_cast<std::int64_t>(seq) - static_cast<std::int64_t>(dequeue_pos_ + 1);
        if (diff != 0) {
            break;
        }

        const UpdateBatchTask task = slot.task;
        BatchCompletion* comp = slot.completion;
        slot.task = UpdateBatchTask{};
        slot.completion = nullptr;
        slot.seq.store(dequeue_pos_ + capacity_, std::memory_order_release);
        ++dequeue_pos_;
        drained_pos_.store(dequeue_pos_, std::memory_order_relaxed);

        if (task.apply_fn != nullptr) {
            task.apply_fn(default_node_payload, task.context);
        }
        if (comp != nullptr) {
            completions_out.push_back(comp);
        }
        ++processed;
    }

    return processed;
}

void UpdateBatcher::notify_completions(
    std::span<BatchCompletion* const> completions,
    bool cancelled
) noexcept {
    for (BatchCompletion* comp : completions) {
        if (comp != nullptr) {
            comp->cancelled.store(cancelled, std::memory_order_relaxed);
            comp->done.store(true, std::memory_order_release);
        }
    }
}

void UpdateBatcher::begin_shutdown() noexcept {
    shutdown_.store(true, std::memory_order_release);
}

std::size_t UpdateBatcher::cancel_pending_on_shutdown() noexcept {
    std::size_t cancelled_count = 0;
    for (;;) {
        Slot& slot = slots_[static_cast<std::size_t>(dequeue_pos_ % capacity_)];
        const std::uint64_t seq = slot.seq.load(std::memory_order_acquire);
        const std::int64_t diff =
            static_cast<std::int64_t>(seq) - static_cast<std::int64_t>(dequeue_pos_ + 1);
        if (diff != 0) {
            break;
        }
        BatchCompletion* comp = slot.completion;
        slot.task = UpdateBatchTask{};
        slot.completion = nullptr;
        slot.seq.store(dequeue_pos_ + capacity_, std::memory_order_release);
        ++dequeue_pos_;
        drained_pos_.store(dequeue_pos_, std::memory_order_relaxed);
        if (comp != nullptr) {
            comp->cancelled.store(true, std::memory_order_relaxed);
            comp->done.store(true, std::memory_order_release);
        }
        ++cancelled_count;
    }
    return cancelled_count;
}

std::size_t UpdateBatcher::approximate_depth() const noexcept {
    const std::uint64_t enq = enqueue_pos_.load(std::memory_order_relaxed);
    const std::uint64_t drn = drained_pos_.load(std::memory_order_relaxed);
    return enq >= drn ? static_cast<std::size_t>(enq - drn) : 0U;
}

}  // namespace opallock
