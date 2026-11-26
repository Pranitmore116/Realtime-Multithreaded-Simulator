#pragma once

#include "index/concurrent_index.hpp"

#include <cstddef>
#include <span>
#include <stdexcept>
#include <vector>

namespace opallock {

/// Configuration parameters for the partitioned concurrent B+ Tree target.
struct PartitionedBPlusTreeConfig {
    std::size_t partition_count{16};
    std::size_t leaf_capacity{64};
    std::size_t internal_capacity{64};
    std::size_t expected_initial_keys{1'000'000};
    LockMode lock_mode{LockMode::OpalHybrid};

    [[nodiscard]] constexpr bool is_valid() const noexcept {
        return partition_count > 0 && leaf_capacity >= 4 && internal_capacity >= 4;
    }
};

/// Partitioned concurrent B+ Tree index (stubbed in Phase 1).
///
/// Future phases (Phases 2-3) will instantiate partitioned subtrees parameterized
/// by RwLock, VersionedLock, McsLock, and OpalHybridLock to evaluate ~1M-key
/// concurrent workloads under varying contention and SMO frequencies.
class PartitionedBPlusTree final : public IConcurrentIndex {
public:
    explicit PartitionedBPlusTree(PartitionedBPlusTreeConfig config = {})
        : config_(config) {
        if (!config_.is_valid()) {
            throw std::invalid_argument("Invalid PartitionedBPlusTreeConfig parameters");
        }
    }

    ~PartitionedBPlusTree() override = default;

    [[nodiscard]] IndexStatus get(Key key, Value& value_out) const override {
        // TODO(Phase 2/3): Traverse partition root -> leaf using configured lock protocol.
        (void)key;
        value_out = 0;
        return IndexStatus::NotImplemented;
    }

    [[nodiscard]] IndexStatus update(Key key, Value new_value) override {
        // TODO(Phase 2/3): Locate leaf and apply update (or submit OPAL batch task).
        (void)key;
        (void)new_value;
        return IndexStatus::NotImplemented;
    }

    [[nodiscard]] IndexStatus insert(Key key, Value value) override {
        // TODO(Phase 2/3): Insert into leaf; trigger SMO split via MCS/exclusive latch when full.
        (void)key;
        (void)value;
        return IndexStatus::NotImplemented;
    }

    [[nodiscard]] IndexStatus range_scan(
        Key start_key,
        std::size_t scan_count,
        std::vector<KeyValue>& results_out
    ) const override {
        // TODO(Phase 2/3): Scan across leaf sibling chain with optimistic/shared validation.
        (void)start_key;
        (void)scan_count;
        results_out.clear();
        return IndexStatus::NotImplemented;
    }

    [[nodiscard]] IndexStatus bulk_load(std::span<const KeyValue> sorted_entries) override {
        // TODO(Phase 2/3): Bulk-construct partitioned leaves and upper internal levels.
        (void)sorted_entries;
        return IndexStatus::NotImplemented;
    }

    [[nodiscard]] LockMode lock_mode() const noexcept override {
        return config_.lock_mode;
    }

    [[nodiscard]] ImplementationStatus implementation_status() const noexcept override {
        return ImplementationStatus::StubOnly;
    }

    [[nodiscard]] IndexStats stats() const override {
        return IndexStats{
            .key_count = 0,
            .partition_count = config_.partition_count,
            .tree_height = 0,
            .leaf_nodes = 0,
            .internal_nodes = 0,
        };
    }

    [[nodiscard]] const PartitionedBPlusTreeConfig& config() const noexcept {
        return config_;
    }

private:
    PartitionedBPlusTreeConfig config_;
    // TODO(Phase 2/3): Partition array, node pools, epoch/safe memory reclamation if required.
};

}  // namespace opallock
