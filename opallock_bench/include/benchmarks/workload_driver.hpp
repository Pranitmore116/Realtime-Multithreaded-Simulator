#pragma once

#include "common/types.hpp"
#include "workload/key_generator.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace opallock::benchmarks {

/// Benchmark workload profiles supported by the OpalLock-Bench harness.
///   - WorkloadA:  50% GET, 50% UPDATE
///   - WorkloadB:  95% GET,  5% UPDATE
///   - WorkloadE:  95% RANGE_SCAN, 5% INSERT (scan-heavy custom profile, default length 20;
///                 explicitly NOT claimed as a byte-for-byte YCSB-E specification)
///   - PhaseShift: Phase 1 (95% GET, 5% UPDATE) -> Phase 2 (10% GET, 90% UPDATE on hot keys)
enum class BenchmarkWorkloadId : std::uint8_t {
    WorkloadA = 0,
    WorkloadB = 1,
    WorkloadE = 2,
    PhaseShift = 3,
};

struct BenchmarkWorkloadSpec {
    BenchmarkWorkloadId id{BenchmarkWorkloadId::WorkloadA};
    std::size_t range_scan_length{20};
    double phase_switch_fraction{0.5};
    HotRegionConfig hot_region{};

    [[nodiscard]] bool validate(std::size_t dataset_size, std::string* error_out = nullptr) const;
};

[[nodiscard]] std::string_view to_string(BenchmarkWorkloadId id) noexcept;
[[nodiscard]] std::optional<BenchmarkWorkloadId> parse_benchmark_workload(std::string_view text) noexcept;

/// Deterministic mapping from roll in `[0, 99]` to operation type for the given workload/phase.
[[nodiscard]] OpType select_workload_operation(
    BenchmarkWorkloadId workload,
    bool in_phase_two,
    std::uint32_t roll_0_to_99
) noexcept;

}  // namespace opallock::benchmarks
