#include "benchmarks/benchmark_runner.hpp"

#include "benchmarks/correctness_validator.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <locale>
#include <mutex>
#include <numeric>
#include <random>
#include <sstream>
#include <thread>
#include <vector>

namespace opallock::benchmarks {
namespace {

class PhaseBarrier {
public:
    explicit PhaseBarrier(std::size_t expected) noexcept : expected_(expected) {}

    void arrive_and_wait() {
        std::unique_lock<std::mutex> lk(mutex_);
        const std::size_t gen = generation_;
        if (++arrived_ == expected_) {
            arrived_ = 0;
            ++generation_;
            cv_.notify_all();
        } else {
            cv_.wait(lk, [this, gen] { return gen != generation_; });
        }
    }

private:
    std::mutex mutex_{};
    std::condition_variable cv_{};
    std::size_t expected_{1};
    std::size_t arrived_{0};
    std::size_t generation_{0};
};

[[nodiscard]] std::string format_timestamp_iso8601() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf{};
#ifdef _WIN32
    gmtime_s(&tm_buf, &tt);
#else
    gmtime_r(&tt, &tm_buf);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

[[nodiscard]] std::string generate_unique_run_id(const std::filesystem::path& output_dir, bool is_smoke) {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &tt);
#else
    localtime_r(&tt, &tm_buf);
#endif
    std::ostringstream base;
    base << (is_smoke ? "smoke_" : "bench_") << std::put_time(&tm_buf, "%Y%m%d_%H%M%S");
    std::string candidate = base.str();
    std::uint32_t suffix = 1;
    while (std::filesystem::exists(output_dir / "raw" / (candidate + "_raw.csv"))) {
        candidate = base.str() + "_" + std::to_string(suffix++);
    }
    return candidate;
}

[[nodiscard]] std::string csv_escape(std::string_view text) {
    bool needs_quotes = false;
    for (const char ch : text) {
        if (ch == ',' || ch == '"' || ch == '\n' || ch == '\r') {
            needs_quotes = true;
            break;
        }
    }
    if (!needs_quotes) {
        return std::string(text);
    }
    std::string out;
    out.reserve(text.size() + 4);
    out.push_back('"');
    for (const char ch : text) {
        if (ch == '"') out.push_back('"');
        out.push_back(ch);
    }
    out.push_back('"');
    return out;
}

[[nodiscard]] LockMode resolve_effective_lock_mode(LockMode base_mode, const BenchmarkSuiteOptions& opts) noexcept {
    if (!opts.adaptive_override_set) {
        return base_mode;
    }
    if (base_mode == LockMode::OpalHybrid && opts.adaptive_enabled) {
        return LockMode::AdaptiveExtension;
    }
    if (base_mode == LockMode::AdaptiveExtension && !opts.adaptive_enabled) {
        return LockMode::OpalHybrid;
    }
    return base_mode;
}

struct alignas(64) WorkerOutcome {
    std::atomic<std::uint64_t> live_ops{0};
    std::uint64_t completed_ops{0};
    std::uint64_t error_count{0};
    std::uint64_t insert_count{0};
    std::uint64_t total_ops_seen_for_sampling{0};
    std::vector<std::uint64_t> latencies_ns;
};

}  // namespace

bool BenchmarkSuiteOptions::validate(std::string* error_out) const {
    auto fail = [&](std::string msg) {
        if (error_out != nullptr) *error_out = std::move(msg);
        return false;
    };

    if (lock_modes.empty()) return fail("lock_modes must not be empty");
    if (workloads.empty()) return fail("workloads must not be empty");
    if (thread_counts.empty()) return fail("thread_counts must not be empty");
    for (const auto t : thread_counts) {
        if (t == 0) return fail("thread_count must be > 0");
    }
    if (dataset_size == 0) return fail("dataset_size must be > 0");
    if (partition_count == 0) return fail("partition_count must be > 0");
    if (leaf_capacity < 4 || internal_capacity < 4) return fail("node capacities must be >= 4");
    if (distribution == KeyDistribution::Zipfian && (!std::isfinite(zipf_theta) || zipf_theta <= 0.0 || zipf_theta >= 1.0)) {
        return fail("zipf_theta must be in (0.0, 1.0) for Zipfian distribution");
    }
    if (range_scan_length == 0) return fail("range_scan_length must be > 0");
    if (!std::isfinite(phase_switch_fraction) || phase_switch_fraction <= 0.0 || phase_switch_fraction >= 1.0) {
        return fail("phase_switch_fraction must be in (0.0, 1.0)");
    }
    if (!hot_region.validate(dataset_size, error_out)) return false;
    if (!std::isfinite(warmup_seconds) || warmup_seconds < 0.0) return fail("warmup_seconds must be >= 0");
    if (max_operations == 0 && (!std::isfinite(measurement_seconds) || measurement_seconds <= 0.0)) {
        return fail("measurement_seconds must be > 0 when max_operations == 0");
    }
    if (repetitions == 0) return fail("repetitions must be > 0");
    if (latency_sample_stride == 0) return fail("latency_sample_stride must be > 0");
    if (max_latency_samples_per_thread == 0) return fail("max_latency_samples_per_thread must be > 0");
    if (output_dir.empty()) return fail("output_dir must not be empty");
    return true;
}

LatencyStats compute_latency_stats(std::vector<std::uint64_t>& samples_ns) {
    LatencyStats out{};
    if (samples_ns.empty()) {
        return out;
    }

    std::sort(samples_ns.begin(), samples_ns.end());
    const std::size_t n = samples_ns.size();
    out.sample_count = static_cast<std::uint64_t>(n);

    double sum = 0.0;
    for (const std::uint64_t v : samples_ns) {
        sum += static_cast<double>(v);
    }
    out.mean_ns = sum / static_cast<double>(n);

    auto percentile = [&](double p) -> double {
        const std::size_t rank = static_cast<std::size_t>(std::ceil(p * static_cast<double>(n)));
        const std::size_t idx = std::min(n - 1, rank > 0 ? rank - 1 : 0U);
        return static_cast<double>(samples_ns[idx]);
    };

    out.p50_ns = percentile(0.50);
    out.p95_ns = percentile(0.95);
    out.p99_ns = percentile(0.99);
    out.max_ns = static_cast<double>(samples_ns.back());
    return out;
}

BenchmarkRunRecord run_single_benchmark(
    const BenchmarkSuiteOptions& opts,
    LockMode lock_mode,
    BenchmarkWorkloadId workload_id,
    std::uint32_t thread_count,
    std::uint32_t repetition_index,
    const std::string& run_id,
    const ZipfianTable* shared_zipf_table,
    const EnvironmentMetadata& env_meta
) {
    const LockMode effective_mode = resolve_effective_lock_mode(lock_mode, opts);
    const std::uint64_t rep_seed = opts.seed + static_cast<std::uint64_t>(repetition_index) * 1009ULL;

    BenchmarkRunRecord rec{};
    rec.run_id = run_id;
    rec.timestamp_iso8601 = format_timestamp_iso8601();
    rec.is_smoke_test = opts.is_smoke_test;
    rec.lock_mode = effective_mode;
    rec.adaptive_enabled = (effective_mode == LockMode::AdaptiveExtension);
    rec.workload = workload_id;
    rec.thread_count = thread_count;
    rec.dataset_size = opts.dataset_size;
    rec.distribution = opts.distribution;
    rec.zipf_theta = (opts.distribution == KeyDistribution::Zipfian) ? opts.zipf_theta : 0.0;
    rec.range_scan_length = opts.range_scan_length;
    rec.seed = rep_seed;
    rec.warmup_seconds = opts.warmup_seconds;
    rec.target_measurement_seconds = opts.measurement_seconds;
    rec.repetition_index = repetition_index;
    rec.latency_sample_stride = opts.latency_sample_stride;
    rec.environment = env_meta;

    const KeyDomainLayout domain{.dataset_size = opts.dataset_size, .key_stride = 16};

    PartitionedBPlusTreeConfig tree_cfg{
        .partition_count = opts.partition_count,
        .leaf_capacity = opts.leaf_capacity,
        .internal_capacity = opts.internal_capacity,
        .expected_initial_keys = opts.dataset_size,
        .lock_mode = effective_mode,
        .key_space_size = domain.key_space_size(),
        .optimistic_max_retries = 16,
        .measure_lock_wait_time = opts.measure_lock_wait_time,
        .opal_batch_capacity = 64,
        .opal_max_batch_size = 32,
        .adaptive_config = AdaptiveControllerConfig{},
    };
    if (effective_mode == LockMode::AdaptiveExtension) {
        tree_cfg.adaptive_config.enabled = true;
    }

    PartitionedBPlusTree tree(tree_cfg);

    // 1. Setup initial dataset outside timed window.
    std::vector<KeyValue> initial_entries;
    initial_entries.reserve(opts.dataset_size);
    for (std::size_t i = 0; i < opts.dataset_size; ++i) {
        const Key k = domain.key_for_index(i);
        initial_entries.push_back(KeyValue{.key = k, .value = encode_benchmark_value(k, 1U)});
    }
    if (tree.bulk_load(initial_entries) != IndexStatus::Ok) {
        rec.ok = false;
        rec.failure_reason = "Initial bulk_load failed";
        return rec;
    }
    initial_entries.clear();
    initial_entries.shrink_to_fit();

    if (opts.run_pre_validation) {
        const ValidationReport pre = validate_pre_run(tree, domain, opts.dataset_size);
        if (!pre.ok) {
            rec.ok = false;
            rec.failure_reason = pre.message;
            return rec;
        }
    }

    // 2. Coordinate worker threads across warm-up and measurement phases.
    const std::size_t n_threads = thread_count;
    PhaseBarrier barrier(n_threads + 1);
    std::atomic<bool> warmup_stop{false};
    std::atomic<bool> measure_stop{false};
    std::atomic<bool> in_phase_two{false};
    std::atomic<std::size_t> finished_workers{0};

    std::vector<WorkerOutcome> worker_outcomes(n_threads);
    std::vector<std::thread> workers;
    workers.reserve(n_threads);

    const std::uint64_t total_budget = opts.max_operations;

    for (std::size_t tid = 0; tid < n_threads; ++tid) {
        workers.emplace_back([&, tid] {
            WorkerOutcome& out = worker_outcomes[tid];
            out.latencies_ns.reserve(opts.max_latency_samples_per_thread);

            ThreadKeySampler sampler(
                rep_seed,
                tid,
                opts.distribution,
                shared_zipf_table,
                domain,
                opts.hot_region
            );
            std::mt19937_64 sample_rng(rep_seed ^ (tid * 0x517cc1b727220a95ULL));
            std::vector<KeyValue> scan_buf;
            scan_buf.reserve(opts.range_scan_length);

            std::uint64_t local_insert_seq = 0;
            std::uint32_t local_epoch = 2;

            auto execute_one_op = [&](bool phase_two_flag, bool count_errors) {
                const std::uint32_t roll = sampler.next_op_roll();
                const OpType op = select_workload_operation(workload_id, phase_two_flag, roll);
                const bool hot = (workload_id == BenchmarkWorkloadId::PhaseShift) && phase_two_flag;

                if (op == OpType::Get) {
                    const Key k = domain.key_for_index(sampler.next_index(hot));
                    Value val = 0;
                    const IndexStatus st = tree.get(k, val);
                    if (count_errors && (st != IndexStatus::Ok || !validate_benchmark_value_tag(k, val))) {
                        ++out.error_count;
                    }
                } else if (op == OpType::Update) {
                    const Key k = domain.key_for_index(sampler.next_index(hot));
                    const IndexStatus st = tree.update(k, encode_benchmark_value(k, local_epoch++));
                    if (count_errors && st != IndexStatus::Ok) {
                        ++out.error_count;
                    }
                } else if (op == OpType::Insert) {
                    const std::uint64_t global_seq =
                        local_insert_seq * static_cast<std::uint64_t>(n_threads) + static_cast<std::uint64_t>(tid);
                    ++local_insert_seq;
                    const Key k = domain.insert_key_for_seq(global_seq);
                    const IndexStatus st = tree.insert(k, encode_benchmark_value(k, 1U));
                    if (st == IndexStatus::Ok) {
                        ++out.insert_count;
                    } else if (count_errors) {
                        ++out.error_count;
                    }
                } else {
                    const Key start_k = domain.key_for_index(sampler.next_index(false));
                    const IndexStatus st = tree.range_scan(start_k, opts.range_scan_length, scan_buf);
                    if (count_errors) {
                        if (st != IndexStatus::Ok || scan_buf.size() > opts.range_scan_length) {
                            ++out.error_count;
                        } else {
                            for (std::size_t i = 0; i < scan_buf.size(); ++i) {
                                if (scan_buf[i].key < start_k ||
                                    !validate_benchmark_value_tag(scan_buf[i].key, scan_buf[i].value)) {
                                    ++out.error_count;
                                    break;
                                }
                                if (i > 0 && scan_buf[i].key <= scan_buf[i - 1].key) {
                                    ++out.error_count;
                                    break;
                                }
                            }
                        }
                    }
                }
            };

            // Warm-up phase (results excluded from measurement totals; insert keys still tracked).
            barrier.arrive_and_wait();
            while (!warmup_stop.load(std::memory_order_acquire)) {
                execute_one_op(/*phase_two_flag=*/false, /*count_errors=*/true);
            }
            barrier.arrive_and_wait();

            // Measurement phase start barrier.
            barrier.arrive_and_wait();

            const std::uint64_t thread_quota = total_budget > 0
                ? (total_budget / n_threads) + (tid < (total_budget % n_threads) ? 1ULL : 0ULL)
                : 0ULL;

            std::uint64_t op_i = 0;
            while (!measure_stop.load(std::memory_order_acquire)) {
                if (thread_quota > 0 && op_i >= thread_quota) {
                    break;
                }
                const bool phase_two_flag = (thread_quota > 0 && workload_id == BenchmarkWorkloadId::PhaseShift)
                    ? (static_cast<double>(op_i) >= static_cast<double>(thread_quota) * opts.phase_switch_fraction)
                    : in_phase_two.load(std::memory_order_relaxed);

                const bool sample_this = ((op_i % opts.latency_sample_stride) == 0ULL);
                const auto t_start = sample_this ? std::chrono::steady_clock::now()
                                                 : std::chrono::steady_clock::time_point{};
                execute_one_op(phase_two_flag, /*count_errors=*/true);
                if (sample_this) {
                    const auto delta = std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now() - t_start
                    ).count();
                    const std::uint64_t ns = delta > 0 ? static_cast<std::uint64_t>(delta) : 0ULL;
                    ++out.total_ops_seen_for_sampling;
                    if (out.latencies_ns.size() < opts.max_latency_samples_per_thread) {
                        out.latencies_ns.push_back(ns);
                    } else {
                        std::uniform_int_distribution<std::uint64_t> rdist(0, out.total_ops_seen_for_sampling - 1);
                        const std::uint64_t j = rdist(sample_rng);
                        if (j < opts.max_latency_samples_per_thread) {
                            out.latencies_ns[static_cast<std::size_t>(j)] = ns;
                        }
                    }
                }
                ++out.completed_ops;
                ++op_i;
                if ((op_i & 255ULL) == 0ULL) {
                    out.live_ops.store(op_i, std::memory_order_relaxed);
                }
            }

            out.live_ops.store(op_i, std::memory_order_relaxed);
            finished_workers.fetch_add(1, std::memory_order_release);
            barrier.arrive_and_wait();
        });
    }

    // Coordinator drives Warm-up -> Reset Metrics -> Measurement -> Join.
    barrier.arrive_and_wait();
    if (opts.warmup_seconds > 0.0) {
        std::this_thread::sleep_for(std::chrono::duration<double>(opts.warmup_seconds));
    }
    warmup_stop.store(true, std::memory_order_release);
    barrier.arrive_and_wait();

    tree.reset_metrics();
    in_phase_two.store(false, std::memory_order_release);

    const auto measure_t0 = std::chrono::steady_clock::now();
    barrier.arrive_and_wait();

    if (total_budget == 0) {
        const auto total_dur = std::chrono::duration<double>(opts.measurement_seconds);
        if (workload_id == BenchmarkWorkloadId::PhaseShift) {
            const auto end_time = measure_t0 + total_dur;
            const auto switch_time = measure_t0 + std::chrono::duration<double>(
                opts.measurement_seconds * opts.phase_switch_fraction
            );
            const double sample_step_sec = std::clamp(opts.measurement_seconds / 20.0, 0.02, 0.50);
            const auto sample_step = std::chrono::duration<double>(sample_step_sec);

            auto prev_tick = measure_t0;
            std::uint64_t prev_total_ops = 0;

            auto record_sample = [&](std::chrono::steady_clock::time_point now_tp, bool phase_two) {
                std::uint64_t cum_ops = 0;
                for (const auto& w : worker_outcomes) {
                    cum_ops += w.live_ops.load(std::memory_order_relaxed);
                }
                const double dt = std::max(1e-6, std::chrono::duration<double>(now_tp - prev_tick).count());
                const std::uint64_t d_ops = cum_ops >= prev_total_ops ? (cum_ops - prev_total_ops) : 0ULL;
                const double tput = static_cast<double>(d_ops) / dt;
                const double elapsed_s = std::chrono::duration<double>(now_tp - measure_t0).count();
                const auto pol = tree.adaptive_policy();
                rec.timeseries.push_back(PhaseTimeseriesPoint{
                    .elapsed_seconds = elapsed_s,
                    .interval_throughput_ops_sec = tput,
                    .interval_throughput_mops = tput / 1'000'000.0,
                    .cumulative_operations = cum_ops,
                    .phase_label = phase_two ? "phase_2_write_heavy" : "phase_1_read_heavy",
                    .adaptive_state = (effective_mode == LockMode::AdaptiveExtension)
                        ? std::string(to_string(pol.state))
                        : "DISABLED",
                });
                prev_tick = now_tp;
                prev_total_ops = cum_ops;
            };

            auto next_tick = measure_t0 + sample_step;
            while (next_tick < end_time) {
                const auto wake = std::min(next_tick, in_phase_two.load(std::memory_order_relaxed) ? end_time : switch_time);
                std::this_thread::sleep_until(wake);
                const auto now_tp = std::chrono::steady_clock::now();
                if (!in_phase_two.load(std::memory_order_relaxed) && now_tp >= switch_time) {
                    in_phase_two.store(true, std::memory_order_release);
                }
                if (now_tp >= next_tick) {
                    record_sample(now_tp, in_phase_two.load(std::memory_order_relaxed));
                    next_tick += sample_step;
                }
            }
            std::this_thread::sleep_until(end_time);
            if (!in_phase_two.load(std::memory_order_relaxed)) {
                in_phase_two.store(true, std::memory_order_release);
            }
            record_sample(std::chrono::steady_clock::now(), true);
        } else {
            std::this_thread::sleep_until(measure_t0 + total_dur);
        }
        measure_stop.store(true, std::memory_order_release);
    }

    barrier.arrive_and_wait();
    const auto measure_t1 = std::chrono::steady_clock::now();

    for (auto& w : workers) {
        w.join();
    }

    const std::chrono::duration<double> elapsed = measure_t1 - measure_t0;
    rec.actual_elapsed_seconds = std::max(1e-9, elapsed.count());

    // 3. Aggregate per-thread stats & validate final index integrity.
    std::uint64_t total_ops = 0;
    std::uint64_t total_errors = 0;
    std::uint64_t total_inserts = 0;
    std::vector<std::uint64_t> all_latencies;

    for (const auto& w : worker_outcomes) {
        total_ops += w.completed_ops;
        total_errors += w.error_count;
        total_inserts += w.insert_count;
        all_latencies.insert(all_latencies.end(), w.latencies_ns.begin(), w.latencies_ns.end());
    }

    rec.total_operations = total_ops;
    rec.throughput_ops_per_sec = static_cast<double>(total_ops) / rec.actual_elapsed_seconds;
    rec.throughput_mops = rec.throughput_ops_per_sec / 1'000'000.0;
    rec.latency = compute_latency_stats(all_latencies);
    rec.metrics = tree.collect_metrics();
    rec.adaptive_transitions = tree.adaptive_transition_history();

    if (finished_workers.load(std::memory_order_acquire) != n_threads) {
        rec.ok = false;
        rec.failure_reason = "Incomplete run: not all worker threads reached finish barrier";
        return rec;
    }

    const ValidationReport post = validate_post_run(tree, opts.dataset_size + total_inserts, total_errors);
    rec.ok = post.ok;
    rec.failure_reason = post.ok ? "" : post.message;
    return rec;
}

std::string raw_csv_header() {
    return "run_id,timestamp_iso8601,is_smoke_test,run_status,failure_reason,lock_mode,lock_provenance,"
           "adaptive_enabled,workload,thread_count,dataset_size,key_distribution,zipf_theta,range_scan_length,"
           "random_seed,warmup_seconds,target_measurement_seconds,actual_elapsed_seconds,repetition_index,"
           "total_operations,throughput_ops_per_sec,throughput_mops,latency_samples,latency_sample_stride,"
           "mean_ns,p50_ns,p95_ns,p99_ns,max_ns,read_operations,write_operations,optimistic_attempts,"
           "optimistic_successes,optimistic_aborts,optimistic_retries,fallback_count,batches_submitted,"
           "batches_processed,batches_formed,avg_batch_size,max_batch_size,queue_wait_avg_ns,"
           "mcs_acquisitions,mcs_wait_avg_ns,leaf_splits,internal_splits,root_splits,smo_total,"
           "adaptive_transitions,adaptive_time_low_ms,adaptive_time_moderate_ms,adaptive_time_high_ms,"
           "compiler,cpp_standard,build_type,optimization_flags,git_commit,cpu_model,physical_cores,"
           "logical_cores,total_ram_mib,os_kernel,cpu_affinity,frequency_scaling";
}

std::string format_raw_csv_row(const BenchmarkRunRecord& rec) {
    const double q_wait_avg = rec.metrics.batch_queue_wait_samples > 0
        ? static_cast<double>(rec.metrics.batch_queue_wait_ns) / static_cast<double>(rec.metrics.batch_queue_wait_samples)
        : 0.0;
    const double mcs_wait_avg = rec.metrics.mcs_wait_samples > 0
        ? static_cast<double>(rec.metrics.mcs_wait_ns) / static_cast<double>(rec.metrics.mcs_wait_samples)
        : 0.0;
    const std::uint64_t smo_total =
        rec.metrics.leaf_splits + rec.metrics.internal_splits + rec.metrics.root_splits;

    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(4)
        << csv_escape(rec.run_id) << ','
        << csv_escape(rec.timestamp_iso8601) << ','
        << (rec.is_smoke_test ? 1 : 0) << ','
        << (rec.ok ? "ok" : "failed") << ','
        << csv_escape(rec.failure_reason) << ','
        << to_string(rec.lock_mode) << ','
        << csv_escape(to_string(provenance_of(rec.lock_mode))) << ','
        << (rec.adaptive_enabled ? 1 : 0) << ','
        << to_string(rec.workload) << ','
        << rec.thread_count << ','
        << rec.dataset_size << ','
        << to_string(rec.distribution) << ','
        << rec.zipf_theta << ','
        << rec.range_scan_length << ','
        << rec.seed << ','
        << rec.warmup_seconds << ','
        << rec.target_measurement_seconds << ','
        << rec.actual_elapsed_seconds << ','
        << rec.repetition_index << ','
        << rec.total_operations << ','
        << rec.throughput_ops_per_sec << ','
        << rec.throughput_mops << ','
        << rec.latency.sample_count << ','
        << rec.latency_sample_stride << ','
        << rec.latency.mean_ns << ','
        << rec.latency.p50_ns << ','
        << rec.latency.p95_ns << ','
        << rec.latency.p99_ns << ','
        << rec.latency.max_ns << ','
        << rec.metrics.read_operations << ','
        << rec.metrics.write_operations << ','
        << rec.metrics.optimistic_attempts << ','
        << rec.metrics.optimistic_validations_succeeded << ','
        << rec.metrics.optimistic_validations_failed << ','
        << rec.metrics.optimistic_retries << ','
        << rec.metrics.optimistic_fallbacks << ','
        << rec.metrics.updates_submitted << ','
        << rec.metrics.updates_processed << ','
        << rec.metrics.batches_formed << ','
        << rec.metrics.average_batch_size() << ','
        << rec.metrics.max_batch_size << ','
        << q_wait_avg << ','
        << rec.metrics.mcs_acquisitions << ','
        << mcs_wait_avg << ','
        << rec.metrics.leaf_splits << ','
        << rec.metrics.internal_splits << ','
        << rec.metrics.root_splits << ','
        << smo_total << ','
        << rec.metrics.adaptive.state_transitions << ','
        << (static_cast<double>(rec.metrics.adaptive.time_in_low_ns) / 1'000'000.0) << ','
        << (static_cast<double>(rec.metrics.adaptive.time_in_moderate_ns) / 1'000'000.0) << ','
        << (static_cast<double>(rec.metrics.adaptive.time_in_high_ns) / 1'000'000.0) << ','
        << csv_escape(rec.environment.compiler) << ','
        << csv_escape(rec.environment.cpp_standard) << ','
        << csv_escape(rec.environment.build_type) << ','
        << csv_escape(rec.environment.optimization_flags) << ','
        << csv_escape(rec.environment.git_commit) << ','
        << csv_escape(rec.environment.cpu_model) << ','
        << rec.environment.physical_cores_str() << ','
        << rec.environment.logical_cores_str() << ','
        << rec.environment.total_ram_mib_str() << ','
        << csv_escape(rec.environment.os_kernel) << ','
        << csv_escape(rec.environment.cpu_affinity) << ','
        << csv_escape(rec.environment.frequency_scaling);
    return oss.str();
}

SuiteExecutionResult execute_benchmark_suite(const BenchmarkSuiteOptions& opts) {
    SuiteExecutionResult suite{};
    std::string err;
    if (!opts.validate(&err)) {
        suite.all_passed = false;
        return suite;
    }

    std::filesystem::create_directories(opts.output_dir / "raw");
    std::filesystem::create_directories(opts.output_dir / "summary");
    std::filesystem::create_directories(opts.output_dir / "configs");
    std::filesystem::create_directories(opts.output_dir / "logs");

    suite.run_id = generate_unique_run_id(opts.output_dir, opts.is_smoke_test);
    suite.raw_csv_path = opts.output_dir / "raw" / (suite.run_id + "_raw.csv");
    suite.summary_csv_path = opts.output_dir / "summary" / (suite.run_id + "_summary.csv");
    suite.config_snapshot_path = opts.output_dir / "configs" / (suite.run_id + "_config.yaml");
    suite.transitions_csv_path = opts.output_dir / "logs" / (suite.run_id + "_adaptive_transitions.csv");
    suite.timeseries_csv_path = opts.output_dir / "logs" / (suite.run_id + "_timeseries.csv");
    suite.failures_log_path = opts.output_dir / "logs" / (suite.run_id + "_failures.log");

    const EnvironmentMetadata env_meta = collect_environment_metadata();

    // Save exact run configuration snapshot.
    {
        std::ofstream cfg_out(suite.config_snapshot_path);
        cfg_out << "run_id: " << suite.run_id << "\n"
                << "is_smoke_test: " << (opts.is_smoke_test ? "true" : "false") << "\n"
                << "dataset_size: " << opts.dataset_size << "\n"
                << "partition_count: " << opts.partition_count << "\n"
                << "leaf_capacity: " << opts.leaf_capacity << "\n"
                << "internal_capacity: " << opts.internal_capacity << "\n"
                << "distribution: " << to_string(opts.distribution) << "\n"
                << "zipf_theta: " << opts.zipf_theta << "\n"
                << "range_scan_length: " << opts.range_scan_length << "\n"
                << "phase_switch_fraction: " << opts.phase_switch_fraction << "\n"
                << "hot_region_start: " << opts.hot_region.hot_region_start << "\n"
                << "hot_region_size: " << opts.hot_region.hot_region_size << "\n"
                << "hot_access_probability: " << opts.hot_region.hot_access_probability << "\n"
                << "seed: " << opts.seed << "\n"
                << "warmup_seconds: " << opts.warmup_seconds << "\n"
                << "measurement_seconds: " << opts.measurement_seconds << "\n"
                << "max_operations: " << opts.max_operations << "\n"
                << "repetitions: " << opts.repetitions << "\n"
                << "latency_sample_stride: " << opts.latency_sample_stride << "\n"
                << "cpu_model: \"" << env_meta.cpu_model << "\"\n"
                << "physical_cores: " << env_meta.physical_cores_str() << "\n"
                << "logical_cores: " << env_meta.logical_cores_str() << "\n"
                << "total_ram_mib: " << env_meta.total_ram_mib_str() << "\n"
                << "os_kernel: \"" << env_meta.os_kernel << "\"\n"
                << "compiler: \"" << env_meta.compiler << "\"\n"
                << "build_type: " << env_meta.build_type << "\n"
                << "git_commit: " << env_meta.git_commit << "\n"
                << "cpu_affinity: " << env_meta.cpu_affinity << "\n";
    }

    std::unique_ptr<ZipfianTable> zipf_table;
    if (opts.distribution == KeyDistribution::Zipfian) {
        zipf_table = std::make_unique<ZipfianTable>(opts.dataset_size, opts.zipf_theta, true);
    }

    std::ofstream raw_out(suite.raw_csv_path);
    raw_out << raw_csv_header() << '\n';

    std::ofstream trans_out(suite.transitions_csv_path);
    trans_out << "run_id,lock_mode,workload,thread_count,repetition,from_state,to_state,timestamp_ns,trigger_reason\n";

    std::ofstream ts_out(suite.timeseries_csv_path);
    ts_out << "run_id,lock_mode,workload,thread_count,repetition,elapsed_seconds,"
              "interval_throughput_ops_sec,interval_throughput_mops,cumulative_operations,"
              "phase_label,adaptive_state\n";

    std::ofstream summary_out(suite.summary_csv_path);
    summary_out << "run_id,is_smoke_test,lock_mode,adaptive_enabled,workload,distribution,zipf_theta,"
                   "thread_count,dataset_size,valid_repetitions,failed_repetitions,"
                   "mean_throughput_ops_sec,min_throughput_ops_sec,max_throughput_ops_sec,"
                   "mean_throughput_mops,mean_p50_ns,mean_p95_ns,mean_p99_ns,"
                   "mean_avg_batch_size,total_smo_count\n";

    bool any_failure = false;
    std::vector<std::string> failure_lines;

    for (const BenchmarkWorkloadId wl : opts.workloads) {
        for (const std::uint32_t tcount : opts.thread_counts) {
            for (const LockMode mode : opts.lock_modes) {
                std::vector<BenchmarkRunRecord> group;
                group.reserve(opts.repetitions);

                for (std::uint32_t rep = 1; rep <= opts.repetitions; ++rep) {
                    BenchmarkRunRecord rec = run_single_benchmark(
                        opts,
                        mode,
                        wl,
                        tcount,
                        rep,
                        suite.run_id,
                        zipf_table.get(),
                        env_meta
                    );
                    raw_out << format_raw_csv_row(rec) << '\n';
                    raw_out.flush();

                    for (const auto& ev : rec.adaptive_transitions) {
                        trans_out << rec.run_id << ','
                                  << to_string(rec.lock_mode) << ','
                                  << to_string(rec.workload) << ','
                                  << rec.thread_count << ','
                                  << rec.repetition_index << ','
                                  << to_string(ev.from_state) << ','
                                  << to_string(ev.to_state) << ','
                                  << ev.timestamp_ns << ','
                                  << csv_escape(ev.trigger_reason) << '\n';
                    }
                    trans_out.flush();

                    for (const auto& pt : rec.timeseries) {
                        ts_out << std::fixed << std::setprecision(4)
                               << rec.run_id << ','
                               << to_string(rec.lock_mode) << ','
                               << to_string(rec.workload) << ','
                               << rec.thread_count << ','
                               << rec.repetition_index << ','
                               << pt.elapsed_seconds << ','
                               << pt.interval_throughput_ops_sec << ','
                               << pt.interval_throughput_mops << ','
                               << pt.cumulative_operations << ','
                               << csv_escape(pt.phase_label) << ','
                               << csv_escape(pt.adaptive_state) << '\n';
                    }
                    ts_out.flush();

                    if (!rec.ok) {
                        any_failure = true;
                        failure_lines.push_back(
                            std::string(to_string(rec.lock_mode)) + " | " +
                            std::string(to_string(rec.workload)) + " | t=" + std::to_string(tcount) +
                            " | rep=" + std::to_string(rep) + " | " + rec.failure_reason
                        );
                    }
                    group.push_back(rec);
                    suite.records.push_back(std::move(rec));
                }

                // Summarize valid repetitions for this configuration.
                std::uint32_t valid_reps = 0;
                std::uint32_t failed_reps = 0;
                double sum_tput = 0.0;
                double min_tput = 0.0;
                double max_tput = 0.0;
                double sum_p50 = 0.0;
                double sum_p95 = 0.0;
                double sum_p99 = 0.0;
                double sum_batch = 0.0;
                std::uint64_t total_smos = 0;

                for (const auto& r : group) {
                    if (!r.ok) {
                        ++failed_reps;
                        continue;
                    }
                    if (valid_reps == 0) {
                        min_tput = r.throughput_ops_per_sec;
                        max_tput = r.throughput_ops_per_sec;
                    } else {
                        min_tput = std::min(min_tput, r.throughput_ops_per_sec);
                        max_tput = std::max(max_tput, r.throughput_ops_per_sec);
                    }
                    sum_tput += r.throughput_ops_per_sec;
                    sum_p50 += r.latency.p50_ns;
                    sum_p95 += r.latency.p95_ns;
                    sum_p99 += r.latency.p99_ns;
                    sum_batch += r.metrics.average_batch_size();
                    total_smos += r.metrics.leaf_splits + r.metrics.internal_splits + r.metrics.root_splits;
                    ++valid_reps;
                }

                const double denom = valid_reps > 0 ? static_cast<double>(valid_reps) : 1.0;
                const LockMode effective_mode = resolve_effective_lock_mode(mode, opts);
                summary_out << std::fixed << std::setprecision(4)
                            << suite.run_id << ','
                            << (opts.is_smoke_test ? 1 : 0) << ','
                            << to_string(effective_mode) << ','
                            << (effective_mode == LockMode::AdaptiveExtension ? 1 : 0) << ','
                            << to_string(wl) << ','
                            << to_string(opts.distribution) << ','
                            << (opts.distribution == KeyDistribution::Zipfian ? opts.zipf_theta : 0.0) << ','
                            << tcount << ','
                            << opts.dataset_size << ','
                            << valid_reps << ','
                            << failed_reps << ','
                            << (valid_reps > 0 ? sum_tput / denom : 0.0) << ','
                            << min_tput << ','
                            << max_tput << ','
                            << (valid_reps > 0 ? (sum_tput / denom) / 1'000'000.0 : 0.0) << ','
                            << (valid_reps > 0 ? sum_p50 / denom : 0.0) << ','
                            << (valid_reps > 0 ? sum_p95 / denom : 0.0) << ','
                            << (valid_reps > 0 ? sum_p99 / denom : 0.0) << ','
                            << (valid_reps > 0 ? sum_batch / denom : 0.0) << ','
                            << total_smos << '\n';
            }
        }
    }

    if (!failure_lines.empty()) {
        std::ofstream fail_out(suite.failures_log_path);
        for (const auto& line : failure_lines) {
            fail_out << line << '\n';
        }
    }

    suite.all_passed = !any_failure;
    return suite;
}

}  // namespace opallock::benchmarks
