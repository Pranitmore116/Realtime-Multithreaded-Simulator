#pragma once

#include "common/types.hpp"
#include "index/bplus_tree.hpp"
#include "workload/key_generator.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace opallock::benchmarks {

struct ValidationReport {
    bool ok{false};
    std::size_t verified_operations{0};
    std::string message{};
};

/// Deterministic initial value encoding so any lookup or scan can validate
/// that a returned key matches its expected key domain or updated epoch.
[[nodiscard]] constexpr Value encode_benchmark_value(Key key, std::uint32_t epoch = 1U) noexcept {
    return ((key & 0xFFFFFFFFULL) << 32) | static_cast<Value>(epoch);
}

[[nodiscard]] constexpr bool validate_benchmark_value_tag(Key key, Value value) noexcept {
    return (value >> 32) == (key & 0xFFFFFFFFULL);
}

/// Runs an isolated single-threaded equivalence check comparing PartitionedBPlusTree
/// against std::map<Key, Value> across GET, UPDATE, INSERT, and RANGE_SCAN.
[[nodiscard]] ValidationReport validate_against_sequential_reference(
    LockMode mode,
    std::uint64_t seed,
    std::size_t operations = 400
);

/// Validates bulk-loaded initial dataset state and structural invariants before timing.
[[nodiscard]] ValidationReport validate_pre_run(
    const PartitionedBPlusTree& tree,
    KeyDomainLayout domain,
    std::size_t expected_keys
);

/// Validates post-run worker error count, expected key count, and tree invariants.
[[nodiscard]] ValidationReport validate_post_run(
    const PartitionedBPlusTree& tree,
    std::size_t expected_keys,
    std::uint64_t worker_errors
);

}  // namespace opallock::benchmarks
