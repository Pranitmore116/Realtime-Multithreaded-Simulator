#pragma once

#include "common/types.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>

namespace opallock {

/// Tail-latency summary statistics measured in nanoseconds during real runs.
struct LatencyStats {
    std::uint64_t sample_count{0};
    double mean_ns{0.0};
    double p50_ns{0.0};
    double p95_ns{0.0};
    double p99_ns{0.0};
    double max_ns{0.0};
};

/// Synchronization-level telemetry counters captured during real runs.
struct LockContentionStats {
    std::uint64_t optimistic_retries{0};
    std::uint64_t batched_updates{0};
    std::uint64_t batch_flushes{0};
    std::uint64_t smo_operations{0};
    std::uint64_t exclusive_acquisitions{0};
    std::uint64_t shared_acquisitions{0};
};

/// Telemetry snapshot for the original AdaptivePhaseController extension.
struct AdaptiveControllerMetrics {
    std::uint8_t current_state{0};
    std::uint64_t state_transitions{0};
    std::uint64_t last_transition_epoch_ns{0};
    std::uint64_t time_in_low_ns{0};
    std::uint64_t time_in_moderate_ns{0};
    std::uint64_t time_in_high_ns{0};
    std::uint64_t cooldown_activations{0};
};

/// Detailed per-thread / aggregated synchronization instrumentation snapshot.
/// Units: all `*_ns` fields are nanoseconds; all `*_operations` / counts are event totals.
struct IndexMetricsSnapshot {
    // General operations
    std::uint64_t read_operations{0};
    std::uint64_t write_operations{0};

    // Optimistic reads (VersionedLock & OpalHybrid)
    std::uint64_t optimistic_attempts{0};
    std::uint64_t optimistic_validations_succeeded{0};
    std::uint64_t optimistic_validations_failed{0};
    std::uint64_t optimistic_retries{0};
    std::uint64_t optimistic_fallbacks{0};

    // Update batching (OpalHybrid)
    std::uint64_t updates_submitted{0};
    std::uint64_t updates_processed{0};
    std::uint64_t batches_formed{0};
    std::uint64_t max_batch_size{0};
    std::uint64_t batch_queue_wait_ns{0};
    std::uint64_t batch_queue_wait_samples{0};
    std::uint64_t batch_processing_ns{0};
    std::uint64_t batch_processing_samples{0};

    // Structural modifications & MCS / RW acquisitions
    std::uint64_t leaf_splits{0};
    std::uint64_t internal_splits{0};
    std::uint64_t root_splits{0};
    std::uint64_t mcs_acquisitions{0};
    std::uint64_t mcs_wait_ns{0};
    std::uint64_t mcs_wait_samples{0};
    std::uint64_t rw_shared_acquisitions{0};
    std::uint64_t rw_exclusive_acquisitions{0};
    std::uint64_t lock_wait_ns{0};
    std::uint64_t lock_wait_samples{0};

    // Adaptive controller snapshot (when enabled)
    AdaptiveControllerMetrics adaptive{};

    [[nodiscard]] double average_batch_size() const noexcept {
        return batches_formed > 0
            ? static_cast<double>(updates_processed) / static_cast<double>(batches_formed)
            : 0.0;
    }
};

/// Cache-line-aligned per-thread atomic metric counters.
/// Single-writer relaxed updates avoid cross-core cache bouncing and RMW overhead
/// while remaining data-race-free when aggregated by snapshot readers.
struct alignas(64) AlignedThreadMetricsSlot {
    std::atomic<std::uint64_t> read_operations{0};
    std::atomic<std::uint64_t> write_operations{0};
    std::atomic<std::uint64_t> optimistic_attempts{0};
    std::atomic<std::uint64_t> optimistic_validations_succeeded{0};
    std::atomic<std::uint64_t> optimistic_validations_failed{0};
    std::atomic<std::uint64_t> optimistic_retries{0};
    std::atomic<std::uint64_t> optimistic_fallbacks{0};

    std::atomic<std::uint64_t> updates_submitted{0};
    std::atomic<std::uint64_t> updates_processed{0};
    std::atomic<std::uint64_t> batches_formed{0};
    std::atomic<std::uint64_t> max_batch_size{0};
    std::atomic<std::uint64_t> batch_queue_wait_ns{0};
    std::atomic<std::uint64_t> batch_queue_wait_samples{0};
    std::atomic<std::uint64_t> batch_processing_ns{0};
    std::atomic<std::uint64_t> batch_processing_samples{0};

    std::atomic<std::uint64_t> leaf_splits{0};
    std::atomic<std::uint64_t> internal_splits{0};
    std::atomic<std::uint64_t> root_splits{0};
    std::atomic<std::uint64_t> mcs_acquisitions{0};
    std::atomic<std::uint64_t> mcs_wait_ns{0};
    std::atomic<std::uint64_t> mcs_wait_samples{0};
    std::atomic<std::uint64_t> rw_shared_acquisitions{0};
    std::atomic<std::uint64_t> rw_exclusive_acquisitions{0};
    std::atomic<std::uint64_t> lock_wait_ns{0};
    std::atomic<std::uint64_t> lock_wait_samples{0};

    static void add_relaxed(std::atomic<std::uint64_t>& counter, std::uint64_t delta) noexcept {
        const std::uint64_t cur = counter.load(std::memory_order_relaxed);
        counter.store(cur + delta, std::memory_order_relaxed);
    }

    static void record_max_relaxed(std::atomic<std::uint64_t>& counter, std::uint64_t candidate) noexcept {
        const std::uint64_t cur = counter.load(std::memory_order_relaxed);
        if (candidate > cur) {
            counter.store(candidate, std::memory_order_relaxed);
        }
    }
};

/// Registry managing per-thread cache-line-aligned slots for one index instance.
/// Thread registration happens once per thread/index pair; steady-state lookups
/// hit a thread-local pointer cache with zero mutex locks or atomic RMWs.
class PerThreadMetricsRegistry {
public:
    PerThreadMetricsRegistry();
    ~PerThreadMetricsRegistry() = default;

    PerThreadMetricsRegistry(const PerThreadMetricsRegistry&) = delete;
    PerThreadMetricsRegistry& operator=(const PerThreadMetricsRegistry&) = delete;

    [[nodiscard]] AlignedThreadMetricsSlot& local_slot();
    [[nodiscard]] IndexMetricsSnapshot snapshot() const;
    void reset();

private:
    struct Storage {
        std::mutex mutex;
        std::deque<AlignedThreadMetricsSlot> slots;
    };

    std::uint64_t registry_id_{0};
    std::shared_ptr<Storage> storage_;
};

/// Single benchmark run record corresponding to one row in results/*.csv.
/// `valid_measurement` must remain false unless produced by an actual benchmark run.
struct BenchmarkResult {
    std::string experiment_name;
    std::string workload_name;
    LockMode lock_mode{LockMode::PessimisticRW};
    LockProvenance lock_provenance{LockProvenance::ConventionalBaseline};
    DistributionType distribution{DistributionType::Uniform};
    double zipf_theta{0.0};
    std::uint32_t thread_count{0};
    std::uint32_t repetition_index{0};
    std::uint64_t total_operations{0};
    double elapsed_seconds{0.0};
    double throughput_ops_per_sec{0.0};
    LatencyStats latency{};
    LockContentionStats contention{};
    bool valid_measurement{false};
};

[[nodiscard]] std::string benchmark_csv_header();
[[nodiscard]] std::string format_benchmark_csv_row(const BenchmarkResult& result);

}  // namespace opallock
