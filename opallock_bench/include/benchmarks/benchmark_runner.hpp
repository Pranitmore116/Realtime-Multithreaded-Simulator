#pragma once

#include "benchmarks/environment_info.hpp"
#include "benchmarks/workload_driver.hpp"
#include "common/types.hpp"
#include "index/bplus_tree.hpp"
#include "metrics/benchmark_metrics.hpp"
#include "workload/key_generator.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace opallock::benchmarks {

/// Complete benchmark sweep configuration supporting CLI and YAML defaults.
struct BenchmarkSuiteOptions {
    std::vector<LockMode> lock_modes{
        LockMode::PessimisticRW,
        LockMode::OptimisticVersion,
        LockMode::McsExclusive,
        LockMode::OpalHybrid,
        LockMode::AdaptiveExtension,
    };
    std::vector<BenchmarkWorkloadId> workloads{BenchmarkWorkloadId::WorkloadA};
    std::vector<std::uint32_t> thread_counts{1};
    std::size_t dataset_size{1'000'000};
    std::size_t partition_count{16};
    std::size_t leaf_capacity{64};
    std::size_t internal_capacity{64};

    KeyDistribution distribution{KeyDistribution::Uniform};
    double zipf_theta{0.99};
    std::size_t range_scan_length{20};
    double phase_switch_fraction{0.5};
    HotRegionConfig hot_region{};

    std::uint64_t seed{42};
    double warmup_seconds{10.0};
    double measurement_seconds{30.0};
    std::uint64_t max_operations{0};  // 0 = duration-driven; >0 = fixed operation budget
    std::uint32_t repetitions{5};
    std::uint32_t latency_sample_stride{64};
    std::size_t max_latency_samples_per_thread{100'000};

    bool adaptive_override_set{false};
    bool adaptive_enabled{false};
    bool measure_lock_wait_time{true};
    bool run_pre_validation{true};
    bool is_smoke_test{false};
    std::filesystem::path output_dir{"results"};

    [[nodiscard]] bool validate(std::string* error_out = nullptr) const;
};

/// Recorded time-series sample during PhaseShift benchmark execution.
struct PhaseTimeseriesPoint {
    double elapsed_seconds{0.0};
    double interval_throughput_ops_sec{0.0};
    double interval_throughput_mops{0.0};
    std::uint64_t cumulative_operations{0};
    std::string phase_label;
    std::string adaptive_state;
};

/// Single completed (or explicitly failed) repetition run record.
struct BenchmarkRunRecord {
    std::string run_id;
    std::string timestamp_iso8601;
    bool is_smoke_test{false};
    bool ok{false};
    std::string failure_reason;

    LockMode lock_mode{LockMode::PessimisticRW};
    bool adaptive_enabled{false};
    BenchmarkWorkloadId workload{BenchmarkWorkloadId::WorkloadA};
    std::uint32_t thread_count{0};
    std::size_t dataset_size{0};
    KeyDistribution distribution{KeyDistribution::Uniform};
    double zipf_theta{0.0};
    std::size_t range_scan_length{20};
    std::uint64_t seed{42};
    double warmup_seconds{0.0};
    double target_measurement_seconds{0.0};
    double actual_elapsed_seconds{0.0};
    std::uint32_t repetition_index{0};

    std::uint64_t total_operations{0};
    double throughput_ops_per_sec{0.0};
    double throughput_mops{0.0};

    std::uint32_t latency_sample_stride{64};
    LatencyStats latency{};
    IndexMetricsSnapshot metrics{};
    std::vector<AdaptiveTransitionEvent> adaptive_transitions;
    std::vector<PhaseTimeseriesPoint> timeseries;
    EnvironmentMetadata environment{};
};

/// Compute exact nearest-rank latency percentiles from raw sample durations (ns).
/// Sorts `samples_ns` in place.
[[nodiscard]] LatencyStats compute_latency_stats(std::vector<std::uint64_t>& samples_ns);

/// Execute a single repetition with pre/post validation, warm-up, barrier sync,
/// and per-thread strided/reservoir latency capture.
[[nodiscard]] BenchmarkRunRecord run_single_benchmark(
    const BenchmarkSuiteOptions& opts,
    LockMode lock_mode,
    BenchmarkWorkloadId workload_id,
    std::uint32_t thread_count,
    std::uint32_t repetition_index,
    const std::string& run_id,
    const ZipfianTable* shared_zipf_table,
    const EnvironmentMetadata& env_meta
);

/// Execute the configured matrix of lock modes x workloads x thread counts x repetitions,
/// writing raw CSV, summary CSV, config snapshot, and transition/failure logs under `output_dir`.
struct SuiteExecutionResult {
    bool all_passed{false};
    std::string run_id;
    std::filesystem::path raw_csv_path;
    std::filesystem::path summary_csv_path;
    std::filesystem::path config_snapshot_path;
    std::filesystem::path transitions_csv_path;
    std::filesystem::path timeseries_csv_path;
    std::filesystem::path failures_log_path;
    std::vector<BenchmarkRunRecord> records;
};

[[nodiscard]] SuiteExecutionResult execute_benchmark_suite(const BenchmarkSuiteOptions& opts);

/// Exposed for CSV schema testing.
[[nodiscard]] std::string raw_csv_header();
[[nodiscard]] std::string format_raw_csv_row(const BenchmarkRunRecord& rec);

}  // namespace opallock::benchmarks
