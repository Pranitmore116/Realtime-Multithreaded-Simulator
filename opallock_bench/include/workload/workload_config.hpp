#pragma once

#include "common/types.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace opallock {

/// Percentage mix of logical index operations (must sum to 100).
struct OperationMix {
    std::uint32_t get_pct{0};
    std::uint32_t update_pct{0};
    std::uint32_t insert_pct{0};
    std::uint32_t range_scan_pct{0};

    [[nodiscard]] constexpr std::uint32_t total_pct() const noexcept {
        return get_pct + update_pct + insert_pct + range_scan_pct;
    }

    [[nodiscard]] constexpr bool is_valid() const noexcept {
        return total_pct() == 100U;
    }
};

/// Key distribution specification (Uniform or Zipfian with parameter theta).
struct DistributionConfig {
    DistributionType type{DistributionType::Uniform};
    double zipf_theta{0.0};

    [[nodiscard]] bool is_valid() const noexcept;
};

/// Individual phase segment inside a dynamic phase-shift workload.
struct PhaseSegment {
    std::string name;
    WorkloadPreset preset{WorkloadPreset::YcsbB};
    DistributionConfig distribution{};
    std::uint32_t duration_seconds{0};
    OperationMix mix{};

    [[nodiscard]] bool is_valid(std::string* error_out = nullptr) const;
};

/// Specification for a single workload profile (YCSB-A, YCSB-B, YCSB-E, or DynamicPhaseShift).
struct WorkloadConfig {
    std::string name;
    WorkloadPreset preset{WorkloadPreset::Custom};
    std::string description;
    OperationMix mix{};
    std::size_t range_scan_min{10};
    std::size_t range_scan_max{50};
    std::vector<PhaseSegment> phases;

    [[nodiscard]] bool is_valid(std::string* error_out = nullptr) const;
};

/// Full experiment sweep configuration parsed from config/experiments.yaml.
struct ExperimentConfig {
    std::string experiment_name{"opallock_ycsb_baseline_vs_opal"};
    std::uint64_t random_seed{20260401ULL};
    std::size_t initial_index_keys{1'000'000};
    std::size_t key_space_size{2'000'000};
    std::uint32_t warmup_seconds{2};
    std::uint32_t measurement_seconds{5};
    std::uint32_t repetitions{3};
    std::size_t range_scan_min{10};
    std::size_t range_scan_max{50};
    std::vector<std::uint32_t> thread_counts{1, 2, 4, 8, 16};
    std::vector<LockMode> lock_modes{
        LockMode::PessimisticRW,
        LockMode::OptimisticVersion,
        LockMode::McsExclusive,
        LockMode::OpalHybrid,
    };
    std::vector<DistributionConfig> distributions;
    std::vector<WorkloadConfig> workloads;

    [[nodiscard]] bool is_valid(std::string* error_out = nullptr) const;
};

struct ConfigLoadResult {
    bool ok{false};
    ExperimentConfig config{};
    std::string error_message{};
};

/// Standard YCSB / phase-shift factory constructors matching planned specifications.
[[nodiscard]] WorkloadConfig make_ycsb_a_workload();
[[nodiscard]] WorkloadConfig make_ycsb_b_workload();
[[nodiscard]] WorkloadConfig make_ycsb_e_workload();
[[nodiscard]] WorkloadConfig make_dynamic_phase_shift_workload();

/// Loads and validates an ExperimentConfig from a structured YAML file without
/// external YAML library dependencies.
[[nodiscard]] ConfigLoadResult load_experiment_config_yaml(const std::filesystem::path& yaml_path);

}  // namespace opallock
