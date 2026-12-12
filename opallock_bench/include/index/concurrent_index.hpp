#pragma once

#include "common/types.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace opallock {

/// Result code returned by concurrent index operations.
enum class IndexStatus : std::uint8_t {
    Ok = 0,
    NotFound = 1,
    AlreadyExists = 2,
    RetryExhausted = 3,
    InvalidArgument = 4,
    NotImplemented = 5
};

/// Structural summary of an index instance.
struct IndexStats {
    std::size_t key_count{0};
    std::size_t partition_count{0};
    std::size_t tree_height{0};
    std::size_t leaf_nodes{0};
    std::size_t internal_nodes{0};
};

/// Pure abstract interface for concurrent ordered in-memory indexes.
///
/// All operations must remain thread-safe in concrete concurrent index implementations.
class IConcurrentIndex {
public:
    IConcurrentIndex() = default;
    virtual ~IConcurrentIndex() = default;

    IConcurrentIndex(const IConcurrentIndex&) = delete;
    IConcurrentIndex& operator=(const IConcurrentIndex&) = delete;
    IConcurrentIndex(IConcurrentIndex&&) = delete;
    IConcurrentIndex& operator=(IConcurrentIndex&&) = delete;

    /// Point lookup (`GET`).
    [[nodiscard]] virtual IndexStatus get(Key key, Value& value_out) const = 0;

    /// In-place point update (`UPDATE`) for an existing key.
    [[nodiscard]] virtual IndexStatus update(Key key, Value new_value) = 0;

    /// Insert a new key-value pair (`INSERT`), potentially triggering an SMO split.
    [[nodiscard]] virtual IndexStatus insert(Key key, Value value) = 0;

    /// Ordered range scan (`RANGE_SCAN`) collecting up to `scan_count` entries starting at `start_key`.
    [[nodiscard]] virtual IndexStatus range_scan(
        Key start_key,
        std::size_t scan_count,
        std::vector<KeyValue>& results_out
    ) const = 0;

    /// Initial dataset population before timed benchmark execution.
    [[nodiscard]] virtual IndexStatus bulk_load(std::span<const KeyValue> sorted_entries) = 0;

    [[nodiscard]] virtual LockMode lock_mode() const noexcept = 0;
    [[nodiscard]] virtual ImplementationStatus implementation_status() const noexcept = 0;
    [[nodiscard]] virtual IndexStats stats() const = 0;
};

}  // namespace opallock
