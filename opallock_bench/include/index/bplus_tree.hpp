#pragma once

#include "index/concurrent_index.hpp"
#include "locks/adaptive_controller.hpp"
#include "locks/mcs_lock.hpp"
#include "locks/opal_hybrid_lock.hpp"
#include "locks/rw_lock.hpp"
#include "locks/versioned_lock.hpp"
#include "metrics/benchmark_metrics.hpp"

#include <atomic>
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
    std::size_t opal_batch_capacity{64};
    std::size_t opal_max_batch_size{32};
    AdaptiveControllerConfig adaptive_config{};

    [[nodiscard]] constexpr bool is_valid() const noexcept {
        return partition_count > 0 && leaf_capacity >= 4 && internal_capacity >= 4 &&
               key_space_size > 0 && opal_batch_capacity > 0 && opal_max_batch_size > 0;
    }
};

/// Partitioned concurrent B+ Tree supporting:
///   1. PessimisticRW (`RwLock`)
///   2. OptimisticVersion (`VersionedLock`)
///   3. McsExclusive (`McsLock`)
///   4. OpalHybrid (`OpalHybridLock` — optimistic reads, fp-batched updates, MCS SMOs)
///   5. AdaptiveExtension (`OpalHybridLock` + original `AdaptivePhaseController`)
///
/// Range Scan Consistency Model:
///   - Cross-partition `range_scan` and `bulk_load` synchronize partitions in strictly
///     ascending partition index order (`0 -> 1 -> ... -> P-1`), guaranteeing deadlock freedom.
///   - Optimistic modes validate all touched partition version tokens together or fall back
///     to ascending shared-locked `FallbackReadGuard`s, preserving point-in-time snapshot
///     consistency across the scanned partition sequence.
///
/// Memory Safety:
///   - Each partition owns all allocated nodes in its internal arena until tree teardown
///     or exclusive `bulk_load()` rebuild.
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
    [[nodiscard]] AdaptivePolicy adaptive_policy() const noexcept;
    [[nodiscard]] std::vector<AdaptiveTransitionEvent> adaptive_transition_history() const;
    void reset_metrics();

    /// Structural and ordering invariant verifier for correctness testing.
    [[nodiscard]] bool verify_invariants(std::string* error_out = nullptr) const;

private:
    PartitionedBPlusTreeConfig config_;
    Key partition_span_{1};
    std::vector<std::unique_ptr<Partition>> partitions_;
    mutable PerThreadMetricsRegistry metrics_;
    mutable AdaptivePhaseController adaptive_controller_;
    mutable std::atomic<std::uint64_t> adaptive_op_counter_{0};
    mutable std::atomic<bool> adaptive_eval_in_progress_{false};
    mutable IndexMetricsSnapshot adaptive_prev_snapshot_{};

    void maybe_step_adaptive_controller() const;

    [[nodiscard]] IndexStatus get_rw(Partition& part, Key key, Value& value_out) const;
    [[nodiscard]] IndexStatus get_optimistic(Partition& part, Key key, Value& value_out) const;
    [[nodiscard]] IndexStatus get_mcs(Partition& part, Key key, Value& value_out) const;
    [[nodiscard]] IndexStatus get_opal(Partition& part, Key key, Value& value_out) const;

    [[nodiscard]] IndexStatus update_in_partition(Partition& part, Key key, Value new_value);
    [[nodiscard]] IndexStatus update_opal(Partition& part, Key key, Value new_value);

    [[nodiscard]] IndexStatus insert_in_partition(Partition& part, Key key, Value value);
    [[nodiscard]] IndexStatus insert_opal(Partition& part, Key key, Value value);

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
    [[nodiscard]] IndexStatus range_scan_opal(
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
