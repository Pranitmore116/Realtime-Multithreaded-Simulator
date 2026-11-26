#pragma once

#include "common/types.hpp"

#include <cstdint>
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
