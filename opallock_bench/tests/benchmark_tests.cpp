#include "benchmarks/benchmark_runner.hpp"
#include "benchmarks/correctness_validator.hpp"
#include "benchmarks/environment_info.hpp"
#include "benchmarks/workload_driver.hpp"
#include "workload/key_generator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, std::string_view expr, int line) {
    if (!condition) {
        ++g_failures;
        std::cerr << "[FAIL] benchmark_tests line " << line << ": " << expr << '\n';
    }
}

#define BENCH_CHECK(cond) check_impl(static_cast<bool>(cond), #cond, __LINE__)

[[nodiscard]] std::size_t count_csv_columns(std::string_view row) {
    std::size_t count = 1;
    bool in_quotes = false;
    for (std::size_t i = 0; i < row.size(); ++i) {
        if (row[i] == '"') {
            in_quotes = !in_quotes;
        } else if (row[i] == ',' && !in_quotes) {
            ++count;
        }
    }
    return count;
}

void test_uniform_and_zipfian_distributions() {
    using namespace opallock;
    using namespace opallock::benchmarks;

    // 1. Uniform distribution covers all buckets roughly evenly
    {
        constexpr std::size_t kN = 100;
        const KeyDomainLayout domain{.dataset_size = kN, .key_stride = 16};
        ThreadKeySampler sampler(42ULL, 0, KeyDistribution::Uniform, nullptr, domain);

        std::vector<std::size_t> counts(kN, 0);
        constexpr std::size_t kSamples = 40'000;
        for (std::size_t i = 0; i < kSamples; ++i) {
            const std::uint64_t idx = sampler.next_index(false);
            BENCH_CHECK(idx < kN);
            ++counts[static_cast<std::size_t>(idx)];
        }
        const auto [min_it, max_it] = std::minmax_element(counts.begin(), counts.end());
        BENCH_CHECK(*min_it > 250);
        BENCH_CHECK(*max_it < 550);
    }

    // 2. Unscrambled Zipfian shows true power-law concentration on low ranks
    {
        constexpr std::size_t kN = 1'000;
        ZipfianTable unscrambled(kN, 0.99, /*scramble=*/false);
        std::mt19937_64 rng(42ULL);
        std::vector<std::size_t> counts(kN, 0);
        constexpr std::size_t kSamples = 50'000;
        for (std::size_t i = 0; i < kSamples; ++i) {
            const std::uint64_t r = unscrambled.sample(rng);
            BENCH_CHECK(r < kN);
            ++counts[static_cast<std::size_t>(r)];
        }
        std::size_t top10_sum = 0;
        for (std::size_t i = 0; i < 10; ++i) top10_sum += counts[i];
        BENCH_CHECK(counts[0] > counts[5]);
        BENCH_CHECK(counts[1] > counts[50]);
        BENCH_CHECK(top10_sum > kSamples / 4);  // Top 1% holds > 25% of accesses
    }

    // 3. Scrambled Zipfian Feistel mapping is a strict bijection over [0, N)
    {
        constexpr std::size_t kN = 1'000;
        ZipfianTable scrambled(kN, 0.99, /*scramble=*/true);
        std::vector<std::uint8_t> seen(kN, 0);
        for (std::uint64_t r = 0; r < kN; ++r) {
            const std::uint64_t mapped = scrambled.scramble_rank(r);
            BENCH_CHECK(mapped < kN);
            BENCH_CHECK(seen[static_cast<std::size_t>(mapped)] == 0);
            seen[static_cast<std::size_t>(mapped)] = 1;
        }
    }

    // 4. Reject invalid Zipfian parameters
    bool threw = false;
    try {
        ZipfianTable bad(100, 1.0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    BENCH_CHECK(threw);
}

void test_workload_proportions_and_hot_region_and_seed_repeatability() {
    using namespace opallock;
    using namespace opallock::benchmarks;

    const KeyDomainLayout domain{.dataset_size = 10'000, .key_stride = 16};
    const HotRegionConfig hot{.hot_region_start = 500, .hot_region_size = 100, .hot_access_probability = 0.90};
    ZipfianTable zipf(10'000, 0.99, true);

    auto measure_proportions = [&](BenchmarkWorkloadId id, bool phase_two) {
        ThreadKeySampler s(42ULL, 0, KeyDistribution::Uniform, nullptr, domain, hot);
        std::size_t get_c = 0;
        std::size_t upd_c = 0;
        std::size_t ins_c = 0;
        std::size_t scan_c = 0;
        constexpr std::size_t kRolls = 50'000;
        for (std::size_t i = 0; i < kRolls; ++i) {
            const OpType op = select_workload_operation(id, phase_two, s.next_op_roll());
            if (op == OpType::Get) ++get_c;
            else if (op == OpType::Update) ++upd_c;
            else if (op == OpType::Insert) ++ins_c;
            else ++scan_c;
        }
        return std::array<double, 4>{
            static_cast<double>(get_c) / kRolls,
            static_cast<double>(upd_c) / kRolls,
            static_cast<double>(ins_c) / kRolls,
            static_cast<double>(scan_c) / kRolls,
        };
    };

    const auto p_a = measure_proportions(BenchmarkWorkloadId::WorkloadA, false);
    BENCH_CHECK(std::abs(p_a[0] - 0.50) < 0.02);
    BENCH_CHECK(std::abs(p_a[1] - 0.50) < 0.02);

    const auto p_b = measure_proportions(BenchmarkWorkloadId::WorkloadB, false);
    BENCH_CHECK(std::abs(p_b[0] - 0.95) < 0.02);
    BENCH_CHECK(std::abs(p_b[1] - 0.05) < 0.02);

    const auto p_e = measure_proportions(BenchmarkWorkloadId::WorkloadE, false);
    BENCH_CHECK(std::abs(p_e[3] - 0.95) < 0.02);
    BENCH_CHECK(std::abs(p_e[2] - 0.05) < 0.02);

    const auto p_ps1 = measure_proportions(BenchmarkWorkloadId::PhaseShift, false);
    BENCH_CHECK(std::abs(p_ps1[0] - 0.95) < 0.02);
    BENCH_CHECK(std::abs(p_ps1[1] - 0.05) < 0.02);

    const auto p_ps2 = measure_proportions(BenchmarkWorkloadId::PhaseShift, true);
    BENCH_CHECK(std::abs(p_ps2[0] - 0.10) < 0.02);
    BENCH_CHECK(std::abs(p_ps2[1] - 0.90) < 0.02);

    // Hot-key region concentration
    {
        ThreadKeySampler s_hot(42ULL, 1, KeyDistribution::Uniform, nullptr, domain, hot);
        std::size_t in_hot = 0;
        constexpr std::size_t kSamples = 10'000;
        for (std::size_t i = 0; i < kSamples; ++i) {
            const std::uint64_t idx = s_hot.next_index(/*use_hot_region=*/true);
            if (idx >= hot.hot_region_start && idx < hot.hot_region_start + hot.hot_region_size) {
                ++in_hot;
            }
        }
        BENCH_CHECK(static_cast<double>(in_hot) / kSamples > 0.85);
    }

    // Fixed-seed repeatability
    {
        ThreadKeySampler s1(42ULL, 3, KeyDistribution::Zipfian, &zipf, domain, hot);
        ThreadKeySampler s2(42ULL, 3, KeyDistribution::Zipfian, &zipf, domain, hot);
        ThreadKeySampler s_diff_seed(99ULL, 3, KeyDistribution::Zipfian, &zipf, domain, hot);
        bool any_diff = false;
        for (int i = 0; i < 64; ++i) {
            const auto a = s1.next_index(false);
            const auto b = s2.next_index(false);
            const auto c = s_diff_seed.next_index(false);
            BENCH_CHECK(a == b);
            BENCH_CHECK(s1.next_op_roll() == s2.next_op_roll());
            if (a != c) any_diff = true;
        }
        BENCH_CHECK(any_diff);
    }

    // KeyDomainLayout insert keys must never collide with initial keys or each other
    {
        std::vector<Key> generated;
        for (std::uint64_t seq = 0; seq < 200; ++seq) {
            const Key k = domain.insert_key_for_seq(seq);
            BENCH_CHECK((k % domain.key_stride) != 0);
            generated.push_back(k);
        }
        std::sort(generated.begin(), generated.end());
        BENCH_CHECK(std::adjacent_find(generated.begin(), generated.end()) == generated.end());
    }
}

void test_latency_percentiles_and_config_validation() {
    using namespace opallock::benchmarks;

    // Empty samples
    std::vector<std::uint64_t> empty;
    const auto s0 = compute_latency_stats(empty);
    BENCH_CHECK(s0.sample_count == 0 && s0.p99_ns == 0.0);

    // 100 shuffled samples [100, 200, ..., 10000]
    std::vector<std::uint64_t> samples(100);
    for (std::size_t i = 0; i < 100; ++i) {
        samples[i] = static_cast<std::uint64_t>((i + 1) * 100);
    }
    std::mt19937_64 rng(7);
    std::shuffle(samples.begin(), samples.end(), rng);
    const auto stats = compute_latency_stats(samples);
    BENCH_CHECK(stats.sample_count == 100);
    BENCH_CHECK(stats.p50_ns == 5000.0);
    BENCH_CHECK(stats.p95_ns == 9500.0);
    BENCH_CHECK(stats.p99_ns == 9900.0);
    BENCH_CHECK(stats.max_ns == 10000.0);
    BENCH_CHECK(std::abs(stats.mean_ns - 5050.0) < 1e-6);

    // Config validation rejections
    BenchmarkSuiteOptions bad_opts{};
    std::string err;
    BENCH_CHECK(bad_opts.validate(&err));

    BenchmarkSuiteOptions zero_threads = bad_opts;
    zero_threads.thread_counts = {0};
    BENCH_CHECK(!zero_threads.validate(&err));

    BenchmarkSuiteOptions bad_theta = bad_opts;
    bad_theta.distribution = opallock::KeyDistribution::Zipfian;
    bad_theta.zipf_theta = 1.2;
    BENCH_CHECK(!bad_theta.validate(&err));

    BenchmarkSuiteOptions bad_hot = bad_opts;
    bad_hot.hot_region.hot_region_start = bad_hot.dataset_size;
    BENCH_CHECK(!bad_hot.validate(&err));

    BenchmarkSuiteOptions bad_switch = bad_opts;
    bad_switch.phase_switch_fraction = 1.0;
    BENCH_CHECK(!bad_switch.validate(&err));
}

void test_sequential_reference_equivalence_and_suite_csv() {
    using namespace opallock;
    using namespace opallock::benchmarks;

    for (const LockMode m : {
             LockMode::PessimisticRW,
             LockMode::OptimisticVersion,
             LockMode::McsExclusive,
             LockMode::OpalHybrid,
             LockMode::AdaptiveExtension,
         }) {
        const ValidationReport rep = validate_against_sequential_reference(m, 42ULL, 400);
        if (!rep.ok) {
            std::cerr << "Sequential equivalence failed (" << to_string(m) << "): " << rep.message << '\n';
        }
        BENCH_CHECK(rep.ok);
    }

    const EnvironmentMetadata env = collect_environment_metadata();
    BENCH_CHECK(!env.compiler.empty());
    BENCH_CHECK(!env.cpp_standard.empty());
    BENCH_CHECK(env.cpu_affinity == "not_pinned");

    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "opallock_bench_phase4_test_out";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);

    // Operation-count driven smoke execution across all 5 lock modes and all 4 workloads
    BenchmarkSuiteOptions opts{};
    opts.is_smoke_test = true;
    opts.dataset_size = 600;
    opts.partition_count = 4;
    opts.leaf_capacity = 8;
    opts.internal_capacity = 8;
    opts.thread_counts = {2};
    opts.workloads = {
        BenchmarkWorkloadId::WorkloadA,
        BenchmarkWorkloadId::WorkloadB,
        BenchmarkWorkloadId::WorkloadE,
        BenchmarkWorkloadId::PhaseShift,
    };
    opts.distribution = KeyDistribution::Zipfian;
    opts.zipf_theta = 0.99;
    opts.range_scan_length = 20;
    opts.hot_region = HotRegionConfig{.hot_region_start = 10, .hot_region_size = 50, .hot_access_probability = 0.90};
    opts.warmup_seconds = 0.0;
    opts.max_operations = 1'200;
    opts.repetitions = 1;
    opts.latency_sample_stride = 1;
    opts.output_dir = tmp_dir;

    const SuiteExecutionResult res = execute_benchmark_suite(opts);
    BENCH_CHECK(res.all_passed);
    BENCH_CHECK(res.records.size() == 20);
    for (const auto& rec : res.records) {
        BENCH_CHECK(rec.ok);
        BENCH_CHECK(rec.total_operations == 1'200);
        BENCH_CHECK(rec.throughput_ops_per_sec > 0.0);
        BENCH_CHECK(rec.latency.sample_count == 1'200);
    }

    // Verify CSV schema alignment and generated artifact files
    BENCH_CHECK(std::filesystem::exists(res.raw_csv_path));
    BENCH_CHECK(std::filesystem::exists(res.summary_csv_path));
    BENCH_CHECK(std::filesystem::exists(res.config_snapshot_path));
    BENCH_CHECK(std::filesystem::exists(res.transitions_csv_path));

    {
        std::ifstream raw_in(res.raw_csv_path);
        std::string header;
        std::string first_row;
        BENCH_CHECK(static_cast<bool>(std::getline(raw_in, header)));
        BENCH_CHECK(static_cast<bool>(std::getline(raw_in, first_row)));
        BENCH_CHECK(count_csv_columns(header) == count_csv_columns(first_row));
    }

    // Duration-driven PhaseShift smoke test verifying timed phase transition & non-overwrite
    BenchmarkSuiteOptions timed_ps = opts;
    timed_ps.lock_modes = {LockMode::AdaptiveExtension};
    timed_ps.workloads = {BenchmarkWorkloadId::PhaseShift};
    timed_ps.max_operations = 0;
    timed_ps.warmup_seconds = 0.02;
    timed_ps.measurement_seconds = 0.12;
    timed_ps.phase_switch_fraction = 0.5;
    const SuiteExecutionResult res2 = execute_benchmark_suite(timed_ps);
    BENCH_CHECK(res2.all_passed);
    BENCH_CHECK(res2.raw_csv_path != res.raw_csv_path);
    BENCH_CHECK(std::filesystem::exists(res.raw_csv_path));  // Previous file preserved!
    BENCH_CHECK(std::filesystem::exists(res2.timeseries_csv_path));
    BENCH_CHECK(!res2.records.empty() && !res2.records[0].timeseries.empty());

    std::filesystem::remove_all(tmp_dir, ec);
}

}  // namespace

int main() {
    test_uniform_and_zipfian_distributions();
    test_workload_proportions_and_hot_region_and_seed_repeatability();
    test_latency_percentiles_and_config_validation();
    test_sequential_reference_equivalence_and_suite_csv();

    if (g_failures == 0) {
        std::cout << "[PASS] All OpalLock-Bench Phase 4 benchmark harness tests passed.\n";
        return 0;
    }

    std::cerr << "[FAIL] " << g_failures << " Phase 4 benchmark test assertion(s) failed.\n";
    return 1;
}
