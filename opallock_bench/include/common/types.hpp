#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

namespace opallock {

/// Fixed-width integer key type used across concurrent index implementations.
using Key = std::uint64_t;

/// Fixed-width integer payload value associated with each indexed key.
using Value = std::uint64_t;

/// Sentinel indicating an uninitialized or invalid key.
inline constexpr Key kInvalidKey = std::numeric_limits<Key>::max();

/// Key-value pair returned by range scans and accepted by bulk loading.
struct KeyValue {
    Key key{0};
    Value value{0};
};

/// Logical workload operations supported by concurrent indexes.
enum class OpType : std::uint8_t {
    Get = 0,
    Update = 1,
    Insert = 2,
    RangeScan = 3
};

/// Operation-aware synchronization classes distinguishing read-only lookups,
/// non-structural updates, and structural modification operations (SMOs).
enum class SyncOpClass : std::uint8_t {
    OptimisticRead = 0,
    BatchedUpdate = 1,
    StructuralModification = 2
};

/// Synchronization mechanisms evaluated in OpalLock-Bench.
enum class LockMode : std::uint8_t {
    /// Conventional pessimistic shared/exclusive reader-writer lock baseline.
    PessimisticRW = 0,
    /// Conventional optimistic version-counter lock baseline.
    OptimisticVersion = 1,
    /// Conventional exclusive FIFO queue lock (Mellor-Crummey & Scott) baseline.
    McsExclusive = 2,
    /// OPAL-inspired operation-aware hybrid lock:
    /// optimistic reads, lightweight function-pointer batched updates, MCS SMOs.
    OpalHybrid = 3,
    /// Original OpalLock-Bench extension (planned for a later phase; distinct from VLDB 2026 Opal).
    AdaptiveExtension = 4
};

/// Research provenance distinguishing paper baselines, OPAL-inspired designs,
/// and original extensions developed in this project.
enum class LockProvenance : std::uint8_t {
    ConventionalBaseline = 0,
    OpalInspiredMechanism = 1,
    OriginalProjectExtension = 2
};

/// Key access distributions for benchmark workloads.
enum class DistributionType : std::uint8_t {
    Uniform = 0,
    Zipfian = 1
};

using KeyDistribution = DistributionType;

/// Standard workload presets defined in experiments.yaml.
enum class WorkloadPreset : std::uint8_t {
    YcsbA = 0,
    YcsbB = 1,
    YcsbE = 2,
    DynamicPhaseShift = 3,
    Custom = 4
};

/// Indicates whether a synchronization primitive or index is a Phase 1 interface stub
/// or a functional implementation.
enum class ImplementationStatus : std::uint8_t {
    StubOnly = 0,
    Implemented = 1
};

[[nodiscard]] std::string_view to_string(OpType op) noexcept;
[[nodiscard]] std::string_view to_string(SyncOpClass op_class) noexcept;
[[nodiscard]] std::string_view to_string(LockMode mode) noexcept;
[[nodiscard]] std::string_view to_string(LockProvenance provenance) noexcept;
[[nodiscard]] std::string_view to_string(DistributionType dist) noexcept;
[[nodiscard]] std::string_view to_string(WorkloadPreset preset) noexcept;
[[nodiscard]] std::string_view to_string(ImplementationStatus status) noexcept;

[[nodiscard]] LockProvenance provenance_of(LockMode mode) noexcept;

[[nodiscard]] std::optional<LockMode> parse_lock_mode(std::string_view text) noexcept;
[[nodiscard]] std::optional<DistributionType> parse_distribution(std::string_view text) noexcept;
[[nodiscard]] std::optional<WorkloadPreset> parse_workload_preset(std::string_view text) noexcept;

[[nodiscard]] SyncOpClass classify_operation(OpType op, bool causes_smo) noexcept;

}  // namespace opallock
