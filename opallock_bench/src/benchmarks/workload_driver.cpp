#include "benchmarks/workload_driver.hpp"

#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <utility>

namespace opallock::benchmarks {
namespace {

[[nodiscard]] std::string to_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (const char raw_ch : s) {
        const auto ch = static_cast<unsigned char>(raw_ch);
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

}  // namespace

std::string_view to_string(BenchmarkWorkloadId id) noexcept {
    switch (id) {
        case BenchmarkWorkloadId::WorkloadA:
            return "workload_a";
        case BenchmarkWorkloadId::WorkloadB:
            return "workload_b";
        case BenchmarkWorkloadId::WorkloadE:
            return "workload_e";
        case BenchmarkWorkloadId::PhaseShift:
            return "phase_shift";
    }
    return "unknown_workload";
}

std::optional<BenchmarkWorkloadId> parse_benchmark_workload(std::string_view text) noexcept {
    const std::string lower = to_lower(text);
    constexpr std::array<std::pair<std::string_view, BenchmarkWorkloadId>, 11> kMap{{
        {"a", BenchmarkWorkloadId::WorkloadA},
        {"ycsb_a", BenchmarkWorkloadId::WorkloadA},
        {"ycsb-a", BenchmarkWorkloadId::WorkloadA},
        {"workload_a", BenchmarkWorkloadId::WorkloadA},
        {"b", BenchmarkWorkloadId::WorkloadB},
        {"ycsb_b", BenchmarkWorkloadId::WorkloadB},
        {"ycsb-b", BenchmarkWorkloadId::WorkloadB},
        {"workload_b", BenchmarkWorkloadId::WorkloadB},
        {"e", BenchmarkWorkloadId::WorkloadE},
        {"ycsb_e", BenchmarkWorkloadId::WorkloadE},
        {"ycsb-e", BenchmarkWorkloadId::WorkloadE},
    }};
    for (const auto& [name, val] : kMap) {
        if (lower == name) return val;
    }
    if (lower == "workload_e") return BenchmarkWorkloadId::WorkloadE;
    if (lower == "phase-shift" || lower == "phase_shift" || lower == "dynamic_phase_shift") {
        return BenchmarkWorkloadId::PhaseShift;
    }
    return std::nullopt;
}

bool BenchmarkWorkloadSpec::validate(std::size_t dataset_size, std::string* error_out) const {
    if (range_scan_length == 0) {
        if (error_out != nullptr) *error_out = "range_scan_length must be > 0";
        return false;
    }
    if (!std::isfinite(phase_switch_fraction) || phase_switch_fraction <= 0.0 || phase_switch_fraction >= 1.0) {
        if (error_out != nullptr) *error_out = "phase_switch_fraction must be in (0.0, 1.0)";
        return false;
    }
    return hot_region.validate(dataset_size, error_out);
}

OpType select_workload_operation(
    BenchmarkWorkloadId workload,
    bool in_phase_two,
    std::uint32_t roll_0_to_99
) noexcept {
    switch (workload) {
        case BenchmarkWorkloadId::WorkloadA:
            // 50% GET, 50% UPDATE
            return roll_0_to_99 < 50U ? OpType::Get : OpType::Update;

        case BenchmarkWorkloadId::WorkloadB:
            // 95% GET, 5% UPDATE
            return roll_0_to_99 < 95U ? OpType::Get : OpType::Update;

        case BenchmarkWorkloadId::WorkloadE:
            // 95% RANGE_SCAN, 5% INSERT (custom scan-heavy profile)
            return roll_0_to_99 < 95U ? OpType::RangeScan : OpType::Insert;

        case BenchmarkWorkloadId::PhaseShift:
            if (!in_phase_two) {
                // Phase 1: 95% GET, 5% UPDATE
                return roll_0_to_99 < 95U ? OpType::Get : OpType::Update;
            }
            // Phase 2: 10% GET, 90% UPDATE (hot-key region)
            return roll_0_to_99 < 10U ? OpType::Get : OpType::Update;
    }
    return OpType::Get;
}

}  // namespace opallock::benchmarks
