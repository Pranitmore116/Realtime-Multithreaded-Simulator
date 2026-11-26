#include "locks/opal_hybrid_lock.hpp"

#include <chrono>

namespace opallock {
namespace {

[[nodiscard]] std::uint64_t elapsed_ns(std::chrono::steady_clock::time_point start) noexcept {
    const auto delta =
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
    return delta > 0 ? static_cast<std::uint64_t>(delta) : 0ULL;
}

}  // namespace

OpalHybridLock::FallbackReadGuard::FallbackReadGuard(const OpalHybridLock& lock)
    : lock_(&lock), owns_lock_(true) {
    lock_->data_gate_.lock_shared();
}

OpalHybridLock::FallbackReadGuard::~FallbackReadGuard() {
    if (owns_lock_ && lock_ != nullptr) {
        unlock();
    }
}

void OpalHybridLock::FallbackReadGuard::unlock() noexcept {
    if (owns_lock_ && lock_ != nullptr) {
        lock_->data_gate_.unlock_shared();
        owns_lock_ = false;
    }
}

OpalHybridLock::NonSmoWriteGuard::NonSmoWriteGuard(OpalHybridLock& lock)
    : lock_(&lock), owns_lock_(true) {
    lock_->data_gate_.lock();
    entry_version_ = lock_->version_.load(std::memory_order_relaxed);
    lock_->version_.store(entry_version_ + 1ULL, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_seq_cst);
}

OpalHybridLock::NonSmoWriteGuard::~NonSmoWriteGuard() {
    if (owns_lock_ && lock_ != nullptr) {
        unlock();
    }
}

void OpalHybridLock::NonSmoWriteGuard::unlock() noexcept {
    if (owns_lock_ && lock_ != nullptr) {
        lock_->version_.store(entry_version_ + 2ULL, std::memory_order_release);
        lock_->data_gate_.unlock();
        owns_lock_ = false;
    }
}

OpalHybridLock::SmoGuard::SmoGuard(OpalHybridLock& lock, McsQNode& qnode)
    : lock_(&lock), qnode_(&qnode), owns_lock_(true) {
    // Fixed lock hierarchy: smo_mcs_lock_ -> data_gate_.
    lock_->smo_mcs_lock_.lock(*qnode_);
    lock_->data_gate_.lock();
    entry_version_ = lock_->version_.load(std::memory_order_relaxed);
    lock_->version_.store(entry_version_ + 1ULL, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_seq_cst);
}

OpalHybridLock::SmoGuard::~SmoGuard() {
    if (owns_lock_ && lock_ != nullptr && qnode_ != nullptr) {
        unlock();
    }
}

void OpalHybridLock::SmoGuard::unlock() noexcept {
    if (owns_lock_ && lock_ != nullptr && qnode_ != nullptr) {
        lock_->version_.store(entry_version_ + 2ULL, std::memory_order_release);
        lock_->data_gate_.unlock();
        lock_->smo_mcs_lock_.unlock(*qnode_);
        owns_lock_ = false;
    }
}

OpalHybridLock::OpalHybridLock(BatcherConfig batch_config, void* default_node_payload)
    : default_node_payload_(default_node_payload),
      batcher_(batch_config) {}

OpalHybridLock::~OpalHybridLock() {
    shutdown();
}

std::optional<VersionToken> OpalHybridLock::try_begin_read() const noexcept {
    const std::uint64_t v = version_.load(std::memory_order_acquire);
    if ((v & 1ULL) != 0ULL) {
        return std::nullopt;
    }
    return VersionToken{v};
}

bool OpalHybridLock::validate_read(VersionToken token) const noexcept {
    if (!token.is_quiescent()) {
        return false;
    }
    return version_.load(std::memory_order_acquire) == token.version;
}

std::uint64_t OpalHybridLock::current_version() const noexcept {
    return version_.load(std::memory_order_acquire);
}

bool OpalHybridLock::try_submit_update(const UpdateBatchTask& task) noexcept {
    return batcher_.try_enqueue(task, nullptr) == BatchSubmitStatus::Enqueued;
}

std::size_t OpalHybridLock::drain_under_data_gate_locked(
    std::size_t batch_limit,
    std::vector<BatchCompletion*>& completions_buf
) noexcept {
    completions_buf.clear();
    data_gate_.lock();
    const std::uint64_t entry_v = version_.load(std::memory_order_relaxed);
    version_.store(entry_v + 1ULL, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_seq_cst);

    const std::size_t processed =
        batcher_.drain_ready_tasks(default_node_payload_, batch_limit, completions_buf);

    // Publish even version BEFORE waking synchronous callers so readers observe
    // committed state immediately once submit_update_and_wait() returns.
    if (processed > 0) {
        version_.store(entry_v + 2ULL, std::memory_order_release);
    } else {
        version_.store(entry_v, std::memory_order_release);
    }
    data_gate_.unlock();

    if (!completions_buf.empty()) {
        UpdateBatcher::notify_completions(completions_buf, /*cancelled=*/false);
    }
    return processed;
}

std::size_t OpalHybridLock::flush_pending_updates(std::size_t batch_limit) {
    while (!batcher_.try_become_combiner()) {
        if (batcher_.approximate_depth() == 0 && !batcher_.is_shutdown()) {
            return 0;
        }
        if (batcher_.is_shutdown()) {
            return 0;
        }
        cpu_relax();
    }

    std::vector<BatchCompletion*> completions;
    completions.reserve(batcher_.capacity());
    const std::size_t processed = drain_under_data_gate_locked(batch_limit, completions);
    batcher_.release_combiner();
    return processed;
}

std::size_t OpalHybridLock::flush_pending_updates() {
    return flush_pending_updates(batcher_.default_batch_limit());
}

bool OpalHybridLock::submit_update_and_wait(
    const UpdateBatchTask& task,
    std::size_t batch_limit,
    std::uint32_t backpressure_spins,
    BatchFlushTelemetry* telemetry_out,
    bool measure_timing
) {
    if (!task.is_well_formed()) {
        return false;
    }

    BatchCompletion completion{};
    std::vector<BatchCompletion*> completions_buf;
    completions_buf.reserve(batcher_.capacity());

    const auto submit_start = measure_timing ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};

    for (;;) {
        const BatchSubmitStatus st = batcher_.try_enqueue(task, &completion);
        if (st == BatchSubmitStatus::Enqueued) {
            break;
        }
        if (st == BatchSubmitStatus::Shutdown || st == BatchSubmitStatus::InvalidTask) {
            return false;
        }
        // Queue full: apply bounded backpressure and assist draining if combiner is free.
        for (std::uint32_t s = 0; s < backpressure_spins; ++s) {
            cpu_relax();
        }
        if (batcher_.try_become_combiner()) {
            if (batcher_.is_shutdown()) {
                (void)batcher_.cancel_pending_on_shutdown();
                batcher_.release_combiner();
                return false;
            }
            (void)drain_under_data_gate_locked(batch_limit, completions_buf);
            batcher_.release_combiner();
        } else {
            cpu_relax();
        }
    }

    while (!completion.done.load(std::memory_order_acquire)) {
        if (batcher_.try_become_combiner()) {
            if (batcher_.is_shutdown()) {
                (void)batcher_.cancel_pending_on_shutdown();
                batcher_.release_combiner();
                break;
            }
            const auto proc_start =
                measure_timing ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            const std::size_t count = drain_under_data_gate_locked(batch_limit, completions_buf);
            if (telemetry_out != nullptr && count > 0) {
                telemetry_out->formed_batch = true;
                telemetry_out->batch_size += count;
                if (measure_timing) {
                    telemetry_out->processing_ns += elapsed_ns(proc_start);
                }
            }
            batcher_.release_combiner();
        } else {
            cpu_relax();
        }
    }

    if (telemetry_out != nullptr && measure_timing) {
        telemetry_out->queue_wait_ns = elapsed_ns(submit_start);
    }

    return !completion.cancelled.load(std::memory_order_relaxed);
}

void OpalHybridLock::shutdown() noexcept {
    batcher_.begin_shutdown();
    while (!batcher_.try_become_combiner()) {
        cpu_relax();
    }
    data_gate_.lock();
    (void)batcher_.cancel_pending_on_shutdown();
    data_gate_.unlock();
    batcher_.release_combiner();
}

}  // namespace opallock
