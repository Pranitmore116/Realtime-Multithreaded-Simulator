#include "benchmarks/benchmark_runner.hpp"
#include "benchmarks/correctness_validator.hpp"
#include "benchmarks/environment_info.hpp"
#include "benchmarks/workload_driver.hpp"
#include "common/types.hpp"
#include "index/bplus_tree.hpp"
#include "locks/mcs_lock.hpp"
#include "locks/opal_hybrid_lock.hpp"
#include "locks/rw_lock.hpp"
#include "locks/versioned_lock.hpp"
#include "workload/workload_config.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

void print_usage(std::string_view program_name) {
    std::cout
        << "OpalLock-Bench v0.4.0 (Phase 4 Benchmark Harness & YCSB Pipeline)\n"
        << "Usage: " << program_name << " [OPTIONS]\n\n"
        << "Config & Inspection Options:\n"
        << "  --help, -h                     Show this help message and exit.\n"
        << "  --version, -v                  Show version and build info.\n"
        << "  --config <path>                Load and apply YAML experiment config.\n"
        << "  --check-config <path>          Validate YAML config and exit without running.\n"
        << "  --validate-only                Validate configuration without running benchmarks.\n"
        << "  --validate-correctness         Run sequential std::map equivalence validation.\n\n"
        << "Benchmark Execution Options:\n"
        << "  --run                          Run configured benchmark.\n"
        << "  --run-suite                    Run full matrix from --config (or defaults).\n"
        << "  --smoke                        Short smoke preset (10k keys, 1s warmup, 2s measure, 1 rep).\n"
        << "  --lock <mode|all>              pessimistic_rw | optimistic_version | mcs_exclusive |\n"
        << "                                 opal_hybrid | adaptive_extension | all (default: all)\n"
        << "  --workload <name|all>          A | B | E | phase-shift | all\n"
        << "  --threads <n[,n...]>           Thread count(s) (default: 1, or YAML thread_counts for suite).\n"
        << "  --dataset-size <n>             Initial key count (default: 1000000).\n"
        << "  --duration <seconds>           Measurement duration per repetition (default: 30).\n"
        << "  --warmup <seconds>             Warm-up duration before timing (default: 10).\n"
        << "  --operations <n>               Fixed measured op budget instead of duration timer.\n"
        << "  --repetitions <n>              Repetitions per configuration (default: 5).\n"
        << "  --distribution <u|z>           uniform | zipfian (default: uniform).\n"
        << "  --theta <val>                  Zipfian skew parameter in (0, 1) (default: 0.99).\n"
        << "  --scan-length <n>              Range scan length (default: 20).\n"
        << "  --seed <n>                     Random seed (default: 42).\n"
        << "  --adaptive <true|false>        Enable/disable AdaptivePhaseController override.\n"
        << "  --hot-start <idx>              Phase-shift Phase 2 hot-key start index (default: 0).\n"
        << "  --hot-size <n>                 Phase-shift Phase 2 hot-key region size (default: 1000).\n"
        << "  --hot-prob <p>                 Phase-shift Phase 2 hot access probability (default: 0.90).\n"
        << "  --switch-fraction <f>          Phase-shift transition fraction in (0, 1) (default: 0.5).\n"
        << "  --latency-stride <n>           Per-thread latency sampling stride (default: 64).\n"
        << "  --output-dir <path>            Output directory (default: results).\n";
}

[[nodiscard]] bool parse_u64_arg(std::string_view text, std::uint64_t& out) noexcept {
    const char* b = text.data();
    const char* e = b + text.size();
    const auto [ptr, ec] = std::from_chars(b, e, out);
    return ec == std::errc{} && ptr == e;
}

[[nodiscard]] bool parse_double_arg(std::string_view text, double& out) noexcept {
    const std::string buf(text);
    char* end_ptr = nullptr;
    out = std::strtod(buf.c_str(), &end_ptr);
    return !buf.empty() && end_ptr == buf.c_str() + buf.size();
}

[[nodiscard]] bool parse_thread_list(std::string_view text, std::vector<std::uint32_t>& out) {
    out.clear();
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t comma = text.find(',', pos);
        const std::string_view tok =
            (comma == std::string_view::npos) ? text.substr(pos) : text.substr(pos, comma - pos);
        std::uint64_t val = 0;
        if (!parse_u64_arg(tok, val) || val == 0 || val > 1024) {
            return false;
        }
        out.push_back(static_cast<std::uint32_t>(val));
        if (comma == std::string_view::npos) break;
        pos = comma + 1;
    }
    return !out.empty();
}

void print_environment_summary(const opallock::benchmarks::EnvironmentMetadata& env) {
    std::cout << "Host Environment:\n"
              << "  CPU:        " << env.cpu_model
              << " (physical=" << env.physical_cores_str()
              << ", logical=" << env.logical_cores_str() << ")\n"
              << "  RAM:        " << env.total_ram_mib_str() << " MiB\n"
              << "  OS/Kernel:  " << env.os_kernel << '\n'
              << "  Compiler:   " << env.compiler << " | " << env.cpp_standard << '\n'
              << "  Build:      " << env.build_type << " (" << env.optimization_flags << ")\n"
              << "  Git Commit: " << env.git_commit << " | CPU Affinity: " << env.cpu_affinity << '\n';
}

void print_experiment_summary(const opallock::ExperimentConfig& cfg) {
    using namespace opallock;
    std::cout << "\nValidated Experiment Specification:\n"
              << "  Experiment:          " << cfg.experiment_name << '\n'
              << "  Initial index keys:  " << cfg.initial_index_keys << '\n'
              << "  Key space size:      " << cfg.key_space_size << '\n'
              << "  Warmup / Measure:    " << cfg.warmup_seconds << "s / " << cfg.measurement_seconds << "s\n"
              << "  Repetitions:         " << cfg.repetitions << '\n'
              << "  Range scan bounds:   [" << cfg.range_scan_min << ", " << cfg.range_scan_max << "]\n"
              << "  Thread counts:       ";
    for (std::size_t i = 0; i < cfg.thread_counts.size(); ++i) {
        if (i > 0) std::cout << ", ";
        std::cout << cfg.thread_counts[i];
    }
    std::cout << "\n  Lock modes (" << cfg.lock_modes.size() << "):\n";
    for (const auto mode : cfg.lock_modes) {
        std::cout << "    * " << to_string(mode) << " (" << to_string(provenance_of(mode)) << ")\n";
    }
    std::cout << "  Workloads (" << cfg.workloads.size() << "):\n";
    for (const auto& wl : cfg.workloads) {
        std::cout << "    * " << wl.name << " [" << to_string(wl.preset) << "]\n";
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    using namespace opallock;
    using namespace opallock::benchmarks;

    const std::span<char*> args(argv, argc > 0 ? static_cast<std::size_t>(argc) : 0U);
    const std::string_view program_name = args.empty() ? "opallock_bench" : args[0];

    std::filesystem::path config_path;
    bool validate_only = false;
    bool validate_correctness = false;
    bool run_requested = false;
    bool run_suite = false;

    BenchmarkSuiteOptions opts{};
    bool lock_set = false;
    bool workload_set = false;
    bool threads_set = false;

    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        auto try_next_val = [&](std::string_view flag, std::string_view& val_out) -> bool {
            if (i + 1 >= args.size()) {
                std::cerr << "Error: " << flag << " requires a value.\n";
                return false;
            }
            val_out = args[++i];
            return true;
        };
        std::string_view flag_val;

        if (arg == "--help" || arg == "-h") {
            print_usage(program_name);
            return 0;
        }
        if (arg == "--version" || arg == "-v") {
            std::cout << "OpalLock-Bench v0.4.0 (C++20 Phase 4 Benchmark Harness)\n";
            return 0;
        }
        if (arg == "--validate-only") {
            validate_only = true;
            continue;
        }
        if (arg == "--validate-correctness") {
            validate_correctness = true;
            continue;
        }
        if (arg == "--run") {
            run_requested = true;
            continue;
        }
        if (arg == "--run-suite") {
            run_requested = true;
            run_suite = true;
            continue;
        }
        if (arg == "--smoke") {
            opts.is_smoke_test = true;
            opts.dataset_size = 10'000;
            opts.warmup_seconds = 1.0;
            opts.measurement_seconds = 2.0;
            opts.repetitions = 1;
            opts.hot_region.hot_region_size = 250;
            run_requested = true;
            continue;
        }
        if (arg == "--config" || arg == "--check-config") {
            if (!try_next_val(arg, flag_val)) return 2;
            config_path = flag_val;
            if (arg == "--check-config") validate_only = true;
            continue;
        }
        if (arg == "--lock") {
            if (!try_next_val(arg, flag_val)) return 2;
            const std::string_view val = flag_val;
            lock_set = true;
            if (val == "all") {
                opts.lock_modes = {
                    LockMode::PessimisticRW,
                    LockMode::OptimisticVersion,
                    LockMode::McsExclusive,
                    LockMode::OpalHybrid,
                    LockMode::AdaptiveExtension,
                };
            } else if (val == "rw" || val == "pessimistic_rw" || val == "rw_lock") {
                opts.lock_modes = {LockMode::PessimisticRW};
            } else if (val == "optimistic" || val == "optimistic_version" || val == "optimistic_versioned") {
                opts.lock_modes = {LockMode::OptimisticVersion};
            } else if (val == "mcs" || val == "mcs_exclusive" || val == "mcs_lock") {
                opts.lock_modes = {LockMode::McsExclusive};
            } else if (val == "opal" || val == "opal_hybrid") {
                opts.lock_modes = {LockMode::OpalHybrid};
            } else if (val == "adaptive" || val == "adaptive_extension") {
                opts.lock_modes = {LockMode::AdaptiveExtension};
            } else {
                std::cerr << "Error: unknown --lock value '" << val << "'.\n";
                return 2;
            }
            run_requested = true;
            continue;
        }
        if (arg == "--workload") {
            if (!try_next_val(arg, flag_val)) return 2;
            const std::string_view val = flag_val;
            workload_set = true;
            if (val == "all") {
                opts.workloads = {
                    BenchmarkWorkloadId::WorkloadA,
                    BenchmarkWorkloadId::WorkloadB,
                    BenchmarkWorkloadId::WorkloadE,
                    BenchmarkWorkloadId::PhaseShift,
                };
            } else {
                const auto parsed = parse_benchmark_workload(val);
                if (!parsed.has_value()) {
                    std::cerr << "Error: unknown --workload value '" << val << "'.\n";
                    return 2;
                }
                opts.workloads = {*parsed};
            }
            run_requested = true;
            continue;
        }
        if (arg == "--threads") {
            if (!try_next_val(arg, flag_val)) return 2;
            if (!parse_thread_list(flag_val, opts.thread_counts)) {
                std::cerr << "Error: invalid --threads specification '" << flag_val << "'.\n";
                return 2;
            }
            threads_set = true;
            run_requested = true;
            continue;
        }
        if (arg == "--dataset-size") {
            std::uint64_t v = 0;
            if (!try_next_val(arg, flag_val) || !parse_u64_arg(flag_val, v) || v == 0) {
                std::cerr << "Error: invalid --dataset-size.\n";
                return 2;
            }
            opts.dataset_size = static_cast<std::size_t>(v);
            continue;
        }
        if (arg == "--duration") {
            if (!try_next_val(arg, flag_val) || !parse_double_arg(flag_val, opts.measurement_seconds) || opts.measurement_seconds <= 0.0) {
                std::cerr << "Error: invalid --duration.\n";
                return 2;
            }
            continue;
        }
        if (arg == "--warmup") {
            if (!try_next_val(arg, flag_val) || !parse_double_arg(flag_val, opts.warmup_seconds) || opts.warmup_seconds < 0.0) {
                std::cerr << "Error: invalid --warmup.\n";
                return 2;
            }
            continue;
        }
        if (arg == "--operations") {
            std::uint64_t v = 0;
            if (!try_next_val(arg, flag_val) || !parse_u64_arg(flag_val, v) || v == 0) {
                std::cerr << "Error: invalid --operations.\n";
                return 2;
            }
            opts.max_operations = v;
            continue;
        }
        if (arg == "--repetitions") {
            std::uint64_t v = 0;
            if (!try_next_val(arg, flag_val) || !parse_u64_arg(flag_val, v) || v == 0) {
                std::cerr << "Error: invalid --repetitions.\n";
                return 2;
            }
            opts.repetitions = static_cast<std::uint32_t>(v);
            continue;
        }
        if (arg == "--distribution") {
            if (!try_next_val(arg, flag_val)) return 2;
            const auto d = parse_distribution(flag_val);
            if (!d.has_value()) {
                std::cerr << "Error: unknown --distribution (use uniform or zipfian).\n";
                return 2;
            }
            opts.distribution = *d;
            continue;
        }
        if (arg == "--theta") {
            if (!try_next_val(arg, flag_val) || !parse_double_arg(flag_val, opts.zipf_theta)) {
                std::cerr << "Error: invalid --theta.\n";
                return 2;
            }
            continue;
        }
        if (arg == "--scan-length") {
            std::uint64_t v = 0;
            if (!try_next_val(arg, flag_val) || !parse_u64_arg(flag_val, v) || v == 0) {
                std::cerr << "Error: invalid --scan-length.\n";
                return 2;
            }
            opts.range_scan_length = static_cast<std::size_t>(v);
            continue;
        }
        if (arg == "--seed") {
            if (!try_next_val(arg, flag_val) || !parse_u64_arg(flag_val, opts.seed)) {
                std::cerr << "Error: invalid --seed.\n";
                return 2;
            }
            continue;
        }
        if (arg == "--adaptive") {
            if (!try_next_val(arg, flag_val)) return 2;
            opts.adaptive_override_set = true;
            if (flag_val == "true" || flag_val == "1" || flag_val == "on") {
                opts.adaptive_enabled = true;
            } else if (flag_val == "false" || flag_val == "0" || flag_val == "off") {
                opts.adaptive_enabled = false;
            } else {
                std::cerr << "Error: --adaptive expects true or false.\n";
                return 2;
            }
            continue;
        }
        if (arg == "--hot-start") {
            std::uint64_t v = 0;
            if (!try_next_val(arg, flag_val) || !parse_u64_arg(flag_val, v)) return 2;
            opts.hot_region.hot_region_start = static_cast<std::size_t>(v);
            continue;
        }
        if (arg == "--hot-size") {
            std::uint64_t v = 0;
            if (!try_next_val(arg, flag_val) || !parse_u64_arg(flag_val, v) || v == 0) return 2;
            opts.hot_region.hot_region_size = static_cast<std::size_t>(v);
            continue;
        }
        if (arg == "--hot-prob") {
            if (!try_next_val(arg, flag_val) || !parse_double_arg(flag_val, opts.hot_region.hot_access_probability)) return 2;
            continue;
        }
        if (arg == "--switch-fraction") {
            if (!try_next_val(arg, flag_val) || !parse_double_arg(flag_val, opts.phase_switch_fraction)) return 2;
            continue;
        }
        if (arg == "--latency-stride") {
            std::uint64_t v = 0;
            if (!try_next_val(arg, flag_val) || !parse_u64_arg(flag_val, v) || v == 0) return 2;
            opts.latency_sample_stride = static_cast<std::uint32_t>(v);
            continue;
        }
        if (arg == "--output-dir") {
            if (!try_next_val(arg, flag_val)) return 2;
            opts.output_dir = flag_val;
            continue;
        }

        std::cerr << "Error: unknown argument '" << arg << "'. Use --help for usage.\n";
        return 2;
    }

    if (!config_path.empty()) {
        const auto loaded = load_experiment_config_yaml(config_path);
        if (!loaded.ok) {
            std::cerr << "Error: " << loaded.error_message << '\n';
            return 1;
        }
        if (validate_only && !run_requested) {
            std::cout << "OpalLock-Bench v0.4.0 — Configuration Validation\n";
            print_environment_summary(collect_environment_metadata());
            print_experiment_summary(loaded.config);
            return 0;
        }
        if (!opts.is_smoke_test) {
            opts.dataset_size = loaded.config.initial_index_keys;
            opts.seed = loaded.config.random_seed;
            opts.warmup_seconds = static_cast<double>(loaded.config.warmup_seconds);
            opts.measurement_seconds = static_cast<double>(loaded.config.measurement_seconds);
            opts.repetitions = loaded.config.repetitions;
            opts.range_scan_length = loaded.config.range_scan_min;
        }
        if (!lock_set) opts.lock_modes = loaded.config.lock_modes;
        if (!threads_set) opts.thread_counts = loaded.config.thread_counts;
        if (run_suite && !workload_set) {
            opts.workloads = {
                BenchmarkWorkloadId::WorkloadA,
                BenchmarkWorkloadId::WorkloadB,
                BenchmarkWorkloadId::WorkloadE,
                BenchmarkWorkloadId::PhaseShift,
            };
        }
    } else if (validate_only) {
        std::cerr << "Error: --validate-only requires --config <path>.\n";
        return 2;
    }

    if (validate_correctness) {
        std::cout << "Running pre-benchmark sequential std::map equivalence validation...\n";
        for (const LockMode m : opts.lock_modes) {
            const auto rep = validate_against_sequential_reference(m, opts.seed, 500);
            std::cout << "  - " << to_string(m) << ": " << (rep.ok ? "PASS" : "FAIL")
                      << " (" << rep.message << ")\n";
            if (!rep.ok) {
                return 1;
            }
        }
        if (!run_requested) {
            return 0;
        }
    }

    if (!run_requested) {
        std::cout << "OpalLock-Bench v0.4.0 — Phase 4 Benchmark Harness\n";
        print_environment_summary(collect_environment_metadata());
        std::cout << "\nUse --help for CLI benchmark options, --validate-correctness to run equivalence checks,\n"
                  << "or --run / --workload <A|B|E|phase-shift> / --smoke to execute benchmarks.\n";
        return 0;
    }

    if (run_suite && !threads_set && config_path.empty()) {
        opts.thread_counts = {1, 2, 4, 8, 16};
    }

    // If user passed --adaptive true without selecting a specific lock, evaluate OPAL hybrid with adaptive.
    if (opts.adaptive_override_set && !lock_set) {
        opts.lock_modes = {
            opts.adaptive_enabled ? LockMode::AdaptiveExtension : LockMode::OpalHybrid
        };
    }

    std::string cfg_err;
    if (!opts.validate(&cfg_err)) {
        std::cerr << "Configuration error: " << cfg_err << '\n';
        return 2;
    }

    const EnvironmentMetadata env = collect_environment_metadata();
    std::cout << "OpalLock-Bench v0.4.0 — Starting "
              << (opts.is_smoke_test ? "SMOKE TEST" : "Benchmark Execution") << '\n';
    print_environment_summary(env);
    for (const auto tc : opts.thread_counts) {
        if (env.logical_cores > 0 && tc > env.logical_cores) {
            std::cout << "[Notice] Requested thread_count=" << tc
                      << " exceeds detected logical_cores=" << env.logical_cores
                      << " (threads will oversubscribe).\n";
        }
    }

    const SuiteExecutionResult res = execute_benchmark_suite(opts);
    std::cout << "\nCompleted run_id=" << res.run_id << " | status=" << (res.all_passed ? "OK" : "FAILED") << '\n'
              << "  Raw CSV:          " << res.raw_csv_path.string() << '\n'
              << "  Summary CSV:      " << res.summary_csv_path.string() << '\n'
              << "  Config Snapshot:  " << res.config_snapshot_path.string() << '\n'
              << "  Transitions CSV:  " << res.transitions_csv_path.string() << '\n';
    if (!res.all_passed) {
        std::cout << "  Failures Log:     " << res.failures_log_path.string() << '\n';
        return 1;
    }
    return 0;
}
