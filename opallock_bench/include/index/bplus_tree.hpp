#pragma once

#include "index/concurrent_index.hpp"
#include "locks/mcs_lock.hpp"
#include "locks/rw_lock.hpp"
#include "locks/versioned_lock.hpp"
#include "metrics/benchmark_metrics.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace opallock {

/// Configuration parameters for the partitioned concurrent B+ Tree.
struct PartitionedBPlusTreeConfig {
    std::size_t partition_count{16};
    std::size_t leaf_capacity{64};
    std::size_t internal_capacity{64};
    std::size_t expected_initial_keys{1'000'000};
    LockMode lock_mode{LockMode::OpalHybrid};
    std::size_t key_space_size{2'000'000};
    std::uint32_t optimistic_max_retries{16};
    bool measure_lock_wait_time{false};

    [[nodiscard]] constexpr bool is_valid() const noexcept {
        return partition_count > 0 && leaf_capacity >= 4 && internal_capacity >= 4 && key_space_size > 0;
    }
};

/// Partitioned concurrent B+ Tree supporting three Phase 2 synchronization baselines:
///   1. PessimisticRW (`RwLock`, shared reads / exclusive writes)
///   2. OptimisticVersion (`VersionedLock`, atomic node fields + validation retry + fallback)
///   3. McsExclusive (`McsLock`, exclusive FIFO queue lock per partition)
///
/// LockMode::OpalHybrid and LockMode::AdaptiveExtension remain intentionally stubbed
/// (`ImplementationStatus::StubOnly`) until Phases 3+.
///
/// Partitioning & Deadlock-Freedom:
///   - Deterministic range partitioning maps monotonic key slices across partitions
///     `[0, partition_count - 1]` (`partition_for_key(k1) <= partition_for_key(k2)` for k1 < k2).
///   - Point operations (`GET`, `UPDATE`, `INSERT`) lock a single partition.
///   - Cross-partition `RANGE_SCAN` and `bulk_load` acquire partition locks strictly in
///     ascending partition index order (`0 -> 1 -> ... -> P-1`), guaranteeing deadlock freedom.
///
/// Memory Safety:
///   - Each partition retains node ownership in an internal arena (`std::unique_ptr<NodeBase>`)
///     until tree teardown or full `bulk_load` replacement, preventing use-after-free during
///     concurrent optimistic traversals without premature lock-free reclamation complexity.
///   - Upward split propagation uses a thread-stack path array, avoiding node parent pointers.
class PartitionedBPlusTree final : public IConcurrentIndex {
public:
    struct NodeBase;
    struct LeafNode;
    struct InternalNode;
    struct Partition;

    explicit PartitionedBPlusTree(PartitionedBPlusTreeConfig config = {});
    ~PartitionedBPlusTree() override;

    [[nodiscard]] IndexStatus get(Key key, Value& value_out) const override;
    [[nodiscard]] IndexStatus update(Key key, Value new_value) override;
    [[nodiscard]] IndexStatus insert(Key key, Value value) override;
    [[nodiscard]] IndexStatus range_scan(
        Key start_key,
        std::size_t scan_count,
        std::vector<KeyValue>& results_out
    ) const override;
    [[nodiscard]] IndexStatus bulk_load(std::span<const KeyValue> sorted_entries) override;

    [[nodiscard]] LockMode lock_mode() const noexcept override {
        return config_.lock_mode;
    }

    [[nodiscard]] ImplementationStatus implementation_status() const noexcept override;
    [[nodiscard]] IndexStats stats() const override;

    [[nodiscard]] const PartitionedBPlusTreeConfig& config() const noexcept {
        return config_;
    }

    [[nodiscard]] std::size_t partition_for_key(Key key) const noexcept;
    [[nodiscard]] IndexMetricsSnapshot collect_metrics() const;
    void reset_metrics();

    /// Structural and ordering invariant verifier for correctness testing.
    [[nodiscard]] bool verify_invariants(std::string* error_out = nullptr) const;

private:
    PartitionedBPlusTreeConfig config_;
    Key partition_span_{1};
    std::vector<std::unique_ptr<Partition>> partitions_;
    mutable PerThreadMetricsRegistry metrics_;

    [[nodiscard]] IndexStatus get_rw(Partition& part, Key key, Value& value_out) const;
    [[nodiscard]] IndexStatus get_optimistic(Partition& part, Key key, Value& value_out) const;
    [[nodiscard]] IndexStatus get_mcs(Partition& part, Key key, Value& value_out) const;

    [[nodiscard]] IndexStatus update_in_partition(Partition& part, Key key, Value new_value);
    [[nodiscard]] IndexStatus insert_in_partition(Partition& part, Key key, Value value);

    [[nodiscard]] IndexStatus range_scan_rw(
        std::size_t start_part,
        Key start_key,
        std::size_t scan_count,
        std::vector<KeyValue>& results_out
    ) const;
    [[nodiscard]] IndexStatus range_scan_optimistic(
        std::size_t start_part,
        Key start_key,
        std::size_t scan_count,
        std::vector<KeyValue>& results_out
    ) const;
    [[nodiscard]] IndexStatus range_scan_mcs(
        std::size_t start_part,
        Key start_key,
        std::size_t scan_count,
        std::vector<KeyValue>& results_out
    ) const;

    void rebuild_partition_locked(Partition& part, std::span<const KeyValue> entries);
    [[nodiscard]] bool verify_partition_unlocked(
        const Partition& part,
        std::size_t partition_idx,
        std::string* error_out
    ) const;
};

}  // namespace opallock
