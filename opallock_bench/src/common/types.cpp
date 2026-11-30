#include "common/types.hpp"

#include <array>
#include <cctype>
#include <cstddef>
#include <string>
#include <utility>

namespace opallock {
namespace {

[[nodiscard]] std::string to_lower_ascii(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (const char raw_ch : input) {
        const auto ch = static_cast<unsigned char>(raw_ch);
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

template <typename EnumT, std::size_t N>
[[nodiscard]] std::optional<EnumT> lookup_enum(
    std::string_view text,
    const std::array<std::pair<std::string_view, EnumT>, N>& table
) noexcept {
    const std::string normalized = to_lower_ascii(text);
    for (const auto& [name, value] : table) {
        if (normalized == name) {
            return value;
        }
    }
    return std::nullopt;
}

}  // namespace

std::string_view to_string(OpType op) noexcept {
    switch (op) {
        case OpType::Get:
            return "GET";
        case OpType::Update:
            return "UPDATE";
        case OpType::Insert:
            return "INSERT";
        case OpType::RangeScan:
            return "RANGE_SCAN";
    }
    return "UNKNOWN_OP";
}

std::string_view to_string(SyncOpClass op_class) noexcept {
    switch (op_class) {
        case SyncOpClass::OptimisticRead:
            return "OPTIMISTIC_READ";
        case SyncOpClass::BatchedUpdate:
            return "BATCHED_UPDATE";
        case SyncOpClass::StructuralModification:
            return "STRUCTURAL_MODIFICATION";
    }
    return "UNKNOWN_SYNC_OP_CLASS";
}

std::string_view to_string(LockMode mode) noexcept {
    switch (mode) {
        case LockMode::PessimisticRW:
            return "pessimistic_rw";
        case LockMode::OptimisticVersion:
            return "optimistic_version";
        case LockMode::McsExclusive:
            return "mcs_exclusive";
        case LockMode::OpalHybrid:
            return "opal_hybrid";
        case LockMode::AdaptiveExtension:
            return "adaptive_extension";
    }
    return "unknown_lock_mode";
}

std::string_view to_string(LockProvenance provenance) noexcept {
    switch (provenance) {
        case LockProvenance::ConventionalBaseline:
            return "Conventional Baseline";
        case LockProvenance::OpalInspiredMechanism:
            return "OPAL-Inspired Mechanism";
        case LockProvenance::OriginalProjectExtension:
            return "Original Project Extension";
    }
    return "Unknown Provenance";
}

std::string_view to_string(DistributionType dist) noexcept {
    switch (dist) {
        case DistributionType::Uniform:
            return "uniform";
        case DistributionType::Zipfian:
            return "zipfian";
    }
    return "unknown_distribution";
}

std::string_view to_string(WorkloadPreset preset) noexcept {
    switch (preset) {
        case WorkloadPreset::YcsbA:
            return "ycsb_a";
        case WorkloadPreset::YcsbB:
            return "ycsb_b";
        case WorkloadPreset::YcsbE:
            return "ycsb_e";
        case WorkloadPreset::DynamicPhaseShift:
            return "dynamic_phase_shift";
        case WorkloadPreset::Custom:
            return "custom";
    }
    return "unknown_workload";
}

std::string_view to_string(ImplementationStatus status) noexcept {
    switch (status) {
        case ImplementationStatus::StubOnly:
            return "stub_only";
        case ImplementationStatus::Implemented:
            return "implemented";
    }
    return "unknown_status";
}

LockProvenance provenance_of(LockMode mode) noexcept {
    switch (mode) {
        case LockMode::PessimisticRW:
        case LockMode::OptimisticVersion:
        case LockMode::McsExclusive:
            return LockProvenance::ConventionalBaseline;
        case LockMode::OpalHybrid:
            return LockProvenance::OpalInspiredMechanism;
        case LockMode::AdaptiveExtension:
            return LockProvenance::OriginalProjectExtension;
    }
    return LockProvenance::ConventionalBaseline;
}

std::optional<LockMode> parse_lock_mode(std::string_view text) noexcept {
    constexpr std::array<std::pair<std::string_view, LockMode>, 8> kModes{{
        {"pessimistic_rw", LockMode::PessimisticRW},
        {"rw_lock", LockMode::PessimisticRW},
        {"optimistic_version", LockMode::OptimisticVersion},
        {"optimistic_versioned", LockMode::OptimisticVersion},
        {"mcs_exclusive", LockMode::McsExclusive},
        {"mcs_lock", LockMode::McsExclusive},
        {"opal_hybrid", LockMode::OpalHybrid},
        {"adaptive_extension", LockMode::AdaptiveExtension},
    }};
    return lookup_enum(text, kModes);
}

std::optional<DistributionType> parse_distribution(std::string_view text) noexcept {
    constexpr std::array<std::pair<std::string_view, DistributionType>, 2> kDistributions{{
        {"uniform", DistributionType::Uniform},
        {"zipfian", DistributionType::Zipfian},
    }};
    return lookup_enum(text, kDistributions);
}

std::optional<WorkloadPreset> parse_workload_preset(std::string_view text) noexcept {
    constexpr std::array<std::pair<std::string_view, WorkloadPreset>, 8> kPresets{{
        {"ycsb_a", WorkloadPreset::YcsbA},
        {"ycsb-a", WorkloadPreset::YcsbA},
        {"ycsb_b", WorkloadPreset::YcsbB},
        {"ycsb-b", WorkloadPreset::YcsbB},
        {"ycsb_e", WorkloadPreset::YcsbE},
        {"ycsb-e", WorkloadPreset::YcsbE},
        {"dynamic_phase_shift", WorkloadPreset::DynamicPhaseShift},
        {"custom", WorkloadPreset::Custom},
    }};
    return lookup_enum(text, kPresets);
}

SyncOpClass classify_operation(OpType op, bool causes_smo) noexcept {
    if (causes_smo) {
        return SyncOpClass::StructuralModification;
    }
    switch (op) {
        case OpType::Get:
        case OpType::RangeScan:
            return SyncOpClass::OptimisticRead;
        case OpType::Update:
        case OpType::Insert:
            return SyncOpClass::BatchedUpdate;
    }
    return SyncOpClass::StructuralModification;
}

}  // namespace opallock
