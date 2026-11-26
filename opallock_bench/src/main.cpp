#include "common/types.hpp"
#include "index/bplus_tree.hpp"
#include "locks/mcs_lock.hpp"
#include "locks/opal_hybrid_lock.hpp"
#include "locks/rw_lock.hpp"
#include "locks/versioned_lock.hpp"
#include "workload/workload_config.hpp"

#include <cstddef>
#include <filesystem>
#include <iostream>
#include <span>
#include <string_view>

namespace {

void print_usage(std::string_view program_name) {
    std::cout
        << "OpalLock-Bench v0.2.0 (Phase 2 Concurrent B+ Tree & Baselines)\n"
        << "Usage: " << program_name << " [OPTIONS]\n\n"
        << "Options:\n"
        << "  --help, -h             Show this help message and exit.\n"
        << "  --version, -v          Show version and build status.\n"
        << "  --config <path>        Path to experiment YAML configuration file.\n"
        << "  --check-config <path>  Alias for --config <path> --validate-only.\n"
        << "  --validate-only        Load and validate configuration without running benchmarks.\n";
}

void print_lock_catalog() {
    using namespace opallock;
    const LockCapabilities caps[] = {
        RwLock::capabilities(),
        VersionedLock::capabilities(),
        McsLock::capabilities(),
        OpalHybridLock::capabilities(),
    };
    std::cout << "Registered synchronization primitives:\n";
    for (const auto& c : caps) {
        std::cout << "  - " << to_string(c.mode)
                  << " | provenance=" << to_string(c.provenance)
                  << " | status=" << to_string(c.status) << '\n';
    }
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
        std::cout << "    * " << to_string(mode)
                  << " (" << to_string(provenance_of(mode)) << ")\n";
    }
    std::cout << "  Distributions (" << cfg.distributions.size() << "):\n";
    for (const auto& dist : cfg.distributions) {
        std::cout << "    * " << to_string(dist.type);
        if (dist.type == DistributionType::Zipfian) {
            std::cout << " (theta=" << dist.zipf_theta << ')';
        }
        std::cout << '\n';
    }
    std::cout << "  Workloads (" << cfg.workloads.size() << "):\n";
    for (const auto& wl : cfg.workloads) {
        std::cout << "    * " << wl.name << " [" << to_string(wl.preset) << "]"
                  << " GET=" << wl.mix.get_pct << "%"
                  << " UPDATE=" << wl.mix.update_pct << "%"
                  << " INSERT=" << wl.mix.insert_pct << "%"
                  << " SCAN=" << wl.mix.range_scan_pct << "%";
        if (!wl.phases.empty()) {
            std::cout << " (phases=" << wl.phases.size() << ')';
        }
        std::cout << '\n';
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    const std::span<char*> args(argv, argc > 0 ? static_cast<std::size_t>(argc) : 0U);
    const std::string_view program_name = args.empty() ? "opallock_bench" : args[0];

    std::filesystem::path config_path;
    bool validate_only = false;

    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        if (arg == "--help" || arg == "-h") {
            print_usage(program_name);
            return 0;
        }
        if (arg == "--version" || arg == "-v") {
            std::cout << "OpalLock-Bench v0.2.0 (C++20 Phase 2 Concurrent Index & Baselines)\n";
            return 0;
        }
        if (arg == "--validate-only") {
            validate_only = true;
            continue;
        }
        if (arg == "--config" || arg == "--check-config") {
            if (i + 1 >= args.size()) {
                std::cerr << "Error: " << arg << " requires a file path argument.\n";
                return 2;
            }
            config_path = args[++i];
            if (arg == "--check-config") {
                validate_only = true;
            }
            continue;
        }
        std::cerr << "Error: unknown argument '" << arg << "'. Use --help for usage.\n";
        return 2;
    }

    std::cout << "OpalLock-Bench v0.2.0 — Phase 2 Concurrent B+ Tree & Baselines\n";
    print_lock_catalog();

    const opallock::PartitionedBPlusTree rw_tree(
        opallock::PartitionedBPlusTreeConfig{.lock_mode = opallock::LockMode::PessimisticRW}
    );
    const opallock::PartitionedBPlusTree opal_tree(
        opallock::PartitionedBPlusTreeConfig{.lock_mode = opallock::LockMode::OpalHybrid}
    );
    std::cout << "PartitionedBPlusTree baseline status (pessimistic_rw/optimistic_version/mcs_exclusive): "
              << opallock::to_string(rw_tree.implementation_status()) << '\n';
    std::cout << "PartitionedBPlusTree OPAL hybrid status (reserved for Phase 3): "
              << opallock::to_string(opal_tree.implementation_status()) << '\n';

    if (!config_path.empty()) {
        const auto loaded = opallock::load_experiment_config_yaml(config_path);
        if (!loaded.ok) {
            std::cerr << "Error: " << loaded.error_message << '\n';
            return 1;
        }
        print_experiment_summary(loaded.config);
    } else if (validate_only) {
        std::cerr << "Error: --validate-only requires --config <path>.\n";
        return 2;
    }

    std::cout << "\nNote: OPAL hybrid synchronization (Phase 3) and YCSB benchmark sweep (Phase 4) are pending.\n";
    return 0;
}
