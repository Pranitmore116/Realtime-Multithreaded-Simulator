#include "metrics/benchmark_metrics.hpp"

#include <algorithm>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace opallock {
namespace {

std::atomic<std::uint64_t> g_next_registry_id{1};

}  // namespace

PerThreadMetricsRegistry::PerThreadMetricsRegistry()
    : registry_id_(g_next_registry_id.fetch_add(1ULL, std::memory_order_relaxed)),
      storage_(std::make_shared<Storage>()) {}

AlignedThreadMetricsSlot& PerThreadMetricsRegistry::local_slot() {
    struct ThreadCache {
        std::uint64_t registry_id{0};
        AlignedThreadMetricsSlot* slot{nullptr};
    };

    // Trivially destructible thread-local cache: monotonically unique registry_id_
    // guarantees stale pointers from destroyed registries are never reused and
    // avoids Windows MinGW non-trivial TLS destructor issues at thread exit.
    thread_local ThreadCache tls_cache{};

    if (tls_cache.registry_id == registry_id_ && tls_cache.slot != nullptr) {
        return *tls_cache.slot;
    }

    std::lock_guard<std::mutex> guard(storage_->mutex);
    AlignedThreadMetricsSlot& created = storage_->slots.emplace_back();
    tls_cache.registry_id = registry_id_;
    tls_cache.slot = &created;
    return created;
}

IndexMetricsSnapshot PerThreadMetricsRegistry::snapshot() const {
    IndexMetricsSnapshot total{};
    std::lock_guard<std::mutex> guard(storage_->mutex);
    for (const auto& slot : storage_->slots) {
        total.read_operations += slot.read_operations.load(std::memory_order_relaxed);
        total.write_operations += slot.write_operations.load(std::memory_order_relaxed);
        total.optimistic_attempts += slot.optimistic_attempts.load(std::memory_order_relaxed);
        total.optimistic_validations_succeeded +=
            slot.optimistic_validations_succeeded.load(std::memory_order_relaxed);
        total.optimistic_validations_failed +=
            slot.optimistic_validations_failed.load(std::memory_order_relaxed);
        total.optimistic_retries += slot.optimistic_retries.load(std::memory_order_relaxed);
        total.optimistic_fallbacks += slot.optimistic_fallbacks.load(std::memory_order_relaxed);

        total.updates_submitted += slot.updates_submitted.load(std::memory_order_relaxed);
        total.updates_processed += slot.updates_processed.load(std::memory_order_relaxed);
        total.batches_formed += slot.batches_formed.load(std::memory_order_relaxed);
        total.max_batch_size = std::max(
            total.max_batch_size,
            slot.max_batch_size.load(std::memory_order_relaxed)
        );
        total.batch_queue_wait_ns += slot.batch_queue_wait_ns.load(std::memory_order_relaxed);
        total.batch_queue_wait_samples += slot.batch_queue_wait_samples.load(std::memory_order_relaxed);
        total.batch_processing_ns += slot.batch_processing_ns.load(std::memory_order_relaxed);
        total.batch_processing_samples += slot.batch_processing_samples.load(std::memory_order_relaxed);

        total.leaf_splits += slot.leaf_splits.load(std::memory_order_relaxed);
        total.internal_splits += slot.internal_splits.load(std::memory_order_relaxed);
        total.root_splits += slot.root_splits.load(std::memory_order_relaxed);
        total.mcs_acquisitions += slot.mcs_acquisitions.load(std::memory_order_relaxed);
        total.mcs_wait_ns += slot.mcs_wait_ns.load(std::memory_order_relaxed);
        total.mcs_wait_samples += slot.mcs_wait_samples.load(std::memory_order_relaxed);
        total.rw_shared_acquisitions += slot.rw_shared_acquisitions.load(std::memory_order_relaxed);
        total.rw_exclusive_acquisitions += slot.rw_exclusive_acquisitions.load(std::memory_order_relaxed);
        total.lock_wait_ns += slot.lock_wait_ns.load(std::memory_order_relaxed);
        total.lock_wait_samples += slot.lock_wait_samples.load(std::memory_order_relaxed);
    }
    return total;
}

void PerThreadMetricsRegistry::reset() {
    std::lock_guard<std::mutex> guard(storage_->mutex);
    for (auto& slot : storage_->slots) {
        slot.read_operations.store(0, std::memory_order_relaxed);
        slot.write_operations.store(0, std::memory_order_relaxed);
        slot.optimistic_attempts.store(0, std::memory_order_relaxed);
        slot.optimistic_validations_succeeded.store(0, std::memory_order_relaxed);
        slot.optimistic_validations_failed.store(0, std::memory_order_relaxed);
        slot.optimistic_retries.store(0, std::memory_order_relaxed);
        slot.optimistic_fallbacks.store(0, std::memory_order_relaxed);

        slot.updates_submitted.store(0, std::memory_order_relaxed);
        slot.updates_processed.store(0, std::memory_order_relaxed);
        slot.batches_formed.store(0, std::memory_order_relaxed);
        slot.max_batch_size.store(0, std::memory_order_relaxed);
        slot.batch_queue_wait_ns.store(0, std::memory_order_relaxed);
        slot.batch_queue_wait_samples.store(0, std::memory_order_relaxed);
        slot.batch_processing_ns.store(0, std::memory_order_relaxed);
        slot.batch_processing_samples.store(0, std::memory_order_relaxed);

        slot.leaf_splits.store(0, std::memory_order_relaxed);
        slot.internal_splits.store(0, std::memory_order_relaxed);
        slot.root_splits.store(0, std::memory_order_relaxed);
        slot.mcs_acquisitions.store(0, std::memory_order_relaxed);
        slot.mcs_wait_ns.store(0, std::memory_order_relaxed);
        slot.mcs_wait_samples.store(0, std::memory_order_relaxed);
        slot.rw_shared_acquisitions.store(0, std::memory_order_relaxed);
        slot.rw_exclusive_acquisitions.store(0, std::memory_order_relaxed);
        slot.lock_wait_ns.store(0, std::memory_order_relaxed);
        slot.lock_wait_samples.store(0, std::memory_order_relaxed);
    }
}

std::string benchmark_csv_header() {
    return "experiment_name,workload_name,lock_mode,lock_provenance,distribution,zipf_theta,"
           "thread_count,repetition_index,total_operations,elapsed_seconds,"
           "throughput_ops_per_sec,latency_samples,mean_ns,p50_ns,p95_ns,p99_ns,max_ns,"
           "optimistic_retries,batched_updates,batch_flushes,smo_operations,"
           "exclusive_acquisitions,shared_acquisitions,valid_measurement";
}

std::string format_benchmark_csv_row(const BenchmarkResult& result) {
    if (!result.valid_measurement) {
        throw std::logic_error(
            "Refusing to serialize unmeasured BenchmarkResult (valid_measurement == false)"
        );
    }

    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(4)
        << result.experiment_name << ','
        << result.workload_name << ','
        << to_string(result.lock_mode) << ','
        << to_string(result.lock_provenance) << ','
        << to_string(result.distribution) << ','
        << result.zipf_theta << ','
        << result.thread_count << ','
        << result.repetition_index << ','
        << result.total_operations << ','
        << result.elapsed_seconds << ','
        << result.throughput_ops_per_sec << ','
        << result.latency.sample_count << ','
        << result.latency.mean_ns << ','
        << result.latency.p50_ns << ','
        << result.latency.p95_ns << ','
        << result.latency.p99_ns << ','
        << result.latency.max_ns << ','
        << result.contention.optimistic_retries << ','
        << result.contention.batched_updates << ','
        << result.contention.batch_flushes << ','
        << result.contention.smo_operations << ','
        << result.contention.exclusive_acquisitions << ','
        << result.contention.shared_acquisitions << ','
        << (result.valid_measurement ? 1 : 0);
    return oss.str();
}

}  // namespace opallock
