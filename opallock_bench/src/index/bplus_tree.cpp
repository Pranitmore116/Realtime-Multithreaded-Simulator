#include "index/bplus_tree.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <limits>
#include <stdexcept>
#include <vector>

namespace opallock {

namespace {

inline constexpr std::size_t kMaxTraversalDepth = 64;

[[nodiscard]] std::uint64_t elapsed_ns_since(std::chrono::steady_clock::time_point start) noexcept {
    const auto end = std::chrono::steady_clock::now();
    const auto delta = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
    return delta > 0 ? static_cast<std::uint64_t>(delta) : 0ULL;
}

}  // namespace

struct PartitionedBPlusTree::NodeBase {
    const bool is_leaf;
    std::atomic<std::uint32_t> count{0};

    explicit NodeBase(bool leaf) noexcept : is_leaf(leaf) {}
    virtual ~NodeBase() = default;
};

struct PartitionedBPlusTree::LeafNode final : public NodeBase {
    std::unique_ptr<std::atomic<Key>[]> keys;
    std::unique_ptr<std::atomic<Value>[]> values;
    std::atomic<LeafNode*> next_leaf{nullptr};

    explicit LeafNode(std::size_t capacity)
        : NodeBase(true),
          keys(std::make_unique<std::atomic<Key>[]>(capacity + 1)),
          values(std::make_unique<std::atomic<Value>[]>(capacity + 1)) {}
};

struct PartitionedBPlusTree::InternalNode final : public NodeBase {
    std::unique_ptr<std::atomic<Key>[]> keys;
    std::unique_ptr<std::atomic<NodeBase*>[]> children;

    explicit InternalNode(std::size_t capacity)
        : NodeBase(false),
          keys(std::make_unique<std::atomic<Key>[]>(capacity + 1)),
          children(std::make_unique<std::atomic<NodeBase*>[]>(capacity + 2)) {}
};

struct alignas(kCacheLineBytes) PartitionedBPlusTree::Partition {
    RwLock rw_lock{};
    VersionedLock versioned_lock{};
    McsLock mcs_lock{};

    std::atomic<NodeBase*> root{nullptr};
    std::atomic<std::size_t> key_count{0};
    std::atomic<std::size_t> tree_height{1};
    std::atomic<std::size_t> leaf_count{0};
    std::atomic<std::size_t> internal_count{0};

    std::vector<std::unique_ptr<NodeBase>> arena;

    LeafNode* allocate_leaf(std::size_t leaf_capacity) {
        auto node = std::make_unique<LeafNode>(leaf_capacity);
        LeafNode* ptr = node.get();
        arena.push_back(std::move(node));
        leaf_count.store(leaf_count.load(std::memory_order_relaxed) + 1, std::memory_order_release);
        return ptr;
    }

    InternalNode* allocate_internal(std::size_t internal_capacity) {
        auto node = std::make_unique<InternalNode>(internal_capacity);
        InternalNode* ptr = node.get();
        arena.push_back(std::move(node));
        internal_count.store(internal_count.load(std::memory_order_relaxed) + 1, std::memory_order_release);
        return ptr;
    }
};

namespace {

using LeafNode = PartitionedBPlusTree::LeafNode;
using InternalNode = PartitionedBPlusTree::InternalNode;
using NodeBase = PartitionedBPlusTree::NodeBase;

struct PathFrame {
    InternalNode* node{nullptr};
    std::size_t child_idx{0};
};

[[nodiscard]] std::size_t find_child_index(const InternalNode* node, Key target, std::size_t internal_cap) noexcept {
    const std::size_t cnt = std::min<std::size_t>(node->count.load(std::memory_order_acquire), internal_cap);
    std::size_t lo = 0;
    std::size_t hi = cnt;
    while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (node->keys[mid].load(std::memory_order_acquire) <= target) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

[[nodiscard]] std::size_t lower_bound_leaf(const LeafNode* leaf, Key target, std::size_t leaf_cap) noexcept {
    const std::size_t cnt = std::min<std::size_t>(leaf->count.load(std::memory_order_acquire), leaf_cap);
    std::size_t lo = 0;
    std::size_t hi = cnt;
    while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (leaf->keys[mid].load(std::memory_order_acquire) < target) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

[[nodiscard]] const LeafNode* find_leaf_locked(
    const PartitionedBPlusTree::Partition& part,
    Key key,
    std::size_t internal_cap
) noexcept {
    const NodeBase* cur = part.root.load(std::memory_order_acquire);
    while (cur != nullptr && !cur->is_leaf) {
        const auto* internal = static_cast<const InternalNode*>(cur);
        const std::size_t idx = find_child_index(internal, key, internal_cap);
        cur = internal->children[idx].load(std::memory_order_acquire);
    }
    return static_cast<const LeafNode*>(cur);
}

[[nodiscard]] LeafNode* find_leaf_with_path(
    PartitionedBPlusTree::Partition& part,
    Key key,
    std::size_t internal_cap,
    std::array<PathFrame, kMaxTraversalDepth>& path_out,
    std::size_t& depth_out
) noexcept {
    depth_out = 0;
    NodeBase* cur = part.root.load(std::memory_order_acquire);
    while (cur != nullptr && !cur->is_leaf) {
        auto* internal = static_cast<InternalNode*>(cur);
        const std::size_t idx = find_child_index(internal, key, internal_cap);
        if (depth_out < kMaxTraversalDepth) {
            path_out[depth_out] = PathFrame{.node = internal, .child_idx = idx};
            ++depth_out;
        }
        cur = internal->children[idx].load(std::memory_order_acquire);
    }
    return static_cast<LeafNode*>(cur);
}

[[nodiscard]] IndexStatus get_in_locked_partition(
    const PartitionedBPlusTree::Partition& part,
    Key key,
    Value& value_out,
    std::size_t leaf_cap,
    std::size_t internal_cap
) noexcept {
    const LeafNode* leaf = find_leaf_locked(part, key, internal_cap);
    if (leaf == nullptr) {
        value_out = 0;
        return IndexStatus::NotFound;
    }
    const std::size_t cnt = std::min<std::size_t>(leaf->count.load(std::memory_order_acquire), leaf_cap);
    const std::size_t pos = lower_bound_leaf(leaf, key, leaf_cap);
    if (pos < cnt && leaf->keys[pos].load(std::memory_order_acquire) == key) {
        value_out = leaf->values[pos].load(std::memory_order_acquire);
        return IndexStatus::Ok;
    }
    value_out = 0;
    return IndexStatus::NotFound;
}

void scan_locked_partition(
    const PartitionedBPlusTree::Partition& part,
    Key start_key,
    std::size_t scan_count,
    std::size_t leaf_cap,
    std::size_t internal_cap,
    std::vector<KeyValue>& results_out
) {
    const LeafNode* leaf = find_leaf_locked(part, start_key, internal_cap);
    if (leaf == nullptr) {
        return;
    }
    std::size_t pos = lower_bound_leaf(leaf, start_key, leaf_cap);
    while (leaf != nullptr && results_out.size() < scan_count) {
        const std::size_t cnt = std::min<std::size_t>(leaf->count.load(std::memory_order_acquire), leaf_cap);
        while (pos < cnt && results_out.size() < scan_count) {
            const Key k = leaf->keys[pos].load(std::memory_order_acquire);
            const Value v = leaf->values[pos].load(std::memory_order_acquire);
            if (k >= start_key) {
                results_out.push_back(KeyValue{.key = k, .value = v});
            }
            ++pos;
        }
        leaf = leaf->next_leaf.load(std::memory_order_acquire);
        pos = 0;
    }
}

[[nodiscard]] IndexStatus update_in_locked_partition(
    PartitionedBPlusTree::Partition& part,
    Key key,
    Value new_value,
    std::size_t leaf_cap,
    std::size_t internal_cap
) noexcept {
    NodeBase* cur = part.root.load(std::memory_order_acquire);
    while (cur != nullptr && !cur->is_leaf) {
        const auto* internal = static_cast<const InternalNode*>(cur);
        const std::size_t idx = find_child_index(internal, key, internal_cap);
        cur = internal->children[idx].load(std::memory_order_acquire);
    }
    auto* leaf = static_cast<LeafNode*>(cur);
    if (leaf == nullptr) {
        return IndexStatus::NotFound;
    }
    const std::size_t cnt = std::min<std::size_t>(leaf->count.load(std::memory_order_acquire), leaf_cap);
    const std::size_t pos = lower_bound_leaf(leaf, key, leaf_cap);
    if (pos < cnt && leaf->keys[pos].load(std::memory_order_acquire) == key) {
        leaf->values[pos].store(new_value, std::memory_order_release);
        return IndexStatus::Ok;
    }
    return IndexStatus::NotFound;
}

[[nodiscard]] IndexStatus insert_in_locked_partition(
    PartitionedBPlusTree::Partition& part,
    Key key,
    Value value,
    std::size_t leaf_cap,
    std::size_t internal_cap
) {
    std::array<PathFrame, kMaxTraversalDepth> path{};
    std::size_t depth = 0;
    LeafNode* leaf = find_leaf_with_path(part, key, internal_cap, path, depth);
    if (leaf == nullptr) {
        return IndexStatus::InvalidArgument;
    }

    const std::size_t cnt = leaf->count.load(std::memory_order_relaxed);
    const std::size_t pos = lower_bound_leaf(leaf, key, leaf_cap);
    if (pos < cnt && leaf->keys[pos].load(std::memory_order_relaxed) == key) {
        return IndexStatus::AlreadyExists;
    }

    // Shift keys/values inside the (leaf_cap + 1)-sized buffer before splitting.
    for (std::size_t i = cnt; i > pos; --i) {
        leaf->keys[i].store(leaf->keys[i - 1].load(std::memory_order_relaxed), std::memory_order_release);
        leaf->values[i].store(leaf->values[i - 1].load(std::memory_order_relaxed), std::memory_order_release);
    }
    leaf->keys[pos].store(key, std::memory_order_release);
    leaf->values[pos].store(value, std::memory_order_release);
    const std::size_t new_cnt = cnt + 1;
    leaf->count.store(static_cast<std::uint32_t>(new_cnt), std::memory_order_release);
    part.key_count.store(part.key_count.load(std::memory_order_relaxed) + 1, std::memory_order_release);

    if (new_cnt <= leaf_cap) {
        return IndexStatus::Ok;
    }

    // Leaf overflow: split (leaf_cap + 1) entries into [0..mid-1] and [mid..new_cnt-1].
    const std::size_t mid = new_cnt / 2;
    const std::size_t right_cnt = new_cnt - mid;
    LeafNode* right_leaf = part.allocate_leaf(leaf_cap);
    for (std::size_t i = 0; i < right_cnt; ++i) {
        right_leaf->keys[i].store(leaf->keys[mid + i].load(std::memory_order_relaxed), std::memory_order_release);
        right_leaf->values[i].store(leaf->values[mid + i].load(std::memory_order_relaxed), std::memory_order_release);
    }
    right_leaf->count.store(static_cast<std::uint32_t>(right_cnt), std::memory_order_release);
    right_leaf->next_leaf.store(leaf->next_leaf.load(std::memory_order_relaxed), std::memory_order_release);

    leaf->count.store(static_cast<std::uint32_t>(mid), std::memory_order_release);
    leaf->next_leaf.store(right_leaf, std::memory_order_release);

    Key promoted_key = right_leaf->keys[0].load(std::memory_order_relaxed);
    NodeBase* right_child = right_leaf;
    NodeBase* left_child = leaf;

    // Propagate splits upward along the stack path.
    while (depth > 0) {
        --depth;
        InternalNode* parent = path[depth].node;
        const std::size_t insert_idx = path[depth].child_idx;
        const std::size_t p_cnt = parent->count.load(std::memory_order_relaxed);

        for (std::size_t i = p_cnt; i > insert_idx; --i) {
            parent->keys[i].store(parent->keys[i - 1].load(std::memory_order_relaxed), std::memory_order_release);
            parent->children[i + 1].store(
                parent->children[i].load(std::memory_order_relaxed),
                std::memory_order_release
            );
        }
        parent->keys[insert_idx].store(promoted_key, std::memory_order_release);
        parent->children[insert_idx + 1].store(right_child, std::memory_order_release);
        const std::size_t p_new_cnt = p_cnt + 1;
        parent->count.store(static_cast<std::uint32_t>(p_new_cnt), std::memory_order_release);

        if (p_new_cnt <= internal_cap) {
            return IndexStatus::Ok;
        }

        // Internal node overflow: push middle separator up rather than copying it.
        const std::size_t p_mid = p_new_cnt / 2;
        const Key up_key = parent->keys[p_mid].load(std::memory_order_relaxed);
        const std::size_t p_right_cnt = p_new_cnt - p_mid - 1;

        InternalNode* right_internal = part.allocate_internal(internal_cap);
        for (std::size_t i = 0; i < p_right_cnt; ++i) {
            right_internal->keys[i].store(
                parent->keys[p_mid + 1 + i].load(std::memory_order_relaxed),
                std::memory_order_release
            );
        }
        for (std::size_t i = 0; i <= p_right_cnt; ++i) {
            right_internal->children[i].store(
                parent->children[p_mid + 1 + i].load(std::memory_order_relaxed),
                std::memory_order_release
            );
        }
        right_internal->count.store(static_cast<std::uint32_t>(p_right_cnt), std::memory_order_release);
        parent->count.store(static_cast<std::uint32_t>(p_mid), std::memory_order_release);

        promoted_key = up_key;
        left_child = parent;
        right_child = right_internal;
    }

    // Root split: create new internal root.
    InternalNode* new_root = part.allocate_internal(internal_cap);
    new_root->keys[0].store(promoted_key, std::memory_order_release);
    new_root->children[0].store(left_child, std::memory_order_release);
    new_root->children[1].store(right_child, std::memory_order_release);
    new_root->count.store(1U, std::memory_order_release);
    part.root.store(new_root, std::memory_order_release);
    part.tree_height.store(part.tree_height.load(std::memory_order_relaxed) + 1, std::memory_order_release);
    return IndexStatus::Ok;
}

}  // namespace

PartitionedBPlusTree::PartitionedBPlusTree(PartitionedBPlusTreeConfig config)
    : config_(config) {
    if (!config_.is_valid()) {
        throw std::invalid_argument("Invalid PartitionedBPlusTreeConfig parameters");
    }

    const Key total_space = static_cast<Key>(config_.key_space_size);
    const Key parts = static_cast<Key>(config_.partition_count);
    partition_span_ = std::max<Key>(1ULL, total_space / parts);

    partitions_.reserve(config_.partition_count);
    for (std::size_t i = 0; i < config_.partition_count; ++i) {
        auto part = std::make_unique<Partition>();
        LeafNode* empty_root = part->allocate_leaf(config_.leaf_capacity);
        part->root.store(empty_root, std::memory_order_release);
        part->tree_height.store(1, std::memory_order_release);
        partitions_.push_back(std::move(part));
    }
}

PartitionedBPlusTree::~PartitionedBPlusTree() = default;

ImplementationStatus PartitionedBPlusTree::implementation_status() const noexcept {
    switch (config_.lock_mode) {
        case LockMode::PessimisticRW:
        case LockMode::OptimisticVersion:
        case LockMode::McsExclusive:
            return ImplementationStatus::Implemented;
        case LockMode::OpalHybrid:
        case LockMode::AdaptiveExtension:
            return ImplementationStatus::StubOnly;
    }
    return ImplementationStatus::StubOnly;
}

std::size_t PartitionedBPlusTree::partition_for_key(Key key) const noexcept {
    const Key raw = key / partition_span_;
    const Key last = static_cast<Key>(config_.partition_count - 1);
    return static_cast<std::size_t>(std::min(raw, last));
}

IndexStatus PartitionedBPlusTree::get(Key key, Value& value_out) const {
    if (implementation_status() != ImplementationStatus::Implemented) {
        value_out = 0;
        return IndexStatus::NotImplemented;
    }

    auto& slot = metrics_.local_slot();
    AlignedThreadMetricsSlot::add_relaxed(slot.read_operations, 1ULL);

    Partition& part = *partitions_[partition_for_key(key)];
    switch (config_.lock_mode) {
        case LockMode::PessimisticRW:
            return get_rw(part, key, value_out);
        case LockMode::OptimisticVersion:
            return get_optimistic(part, key, value_out);
        case LockMode::McsExclusive:
            return get_mcs(part, key, value_out);
        case LockMode::OpalHybrid:
        case LockMode::AdaptiveExtension:
            break;
    }
    value_out = 0;
    return IndexStatus::NotImplemented;
}

IndexStatus PartitionedBPlusTree::update(Key key, Value new_value) {
    if (implementation_status() != ImplementationStatus::Implemented) {
        return IndexStatus::NotImplemented;
    }

    auto& slot = metrics_.local_slot();
    AlignedThreadMetricsSlot::add_relaxed(slot.write_operations, 1ULL);

    Partition& part = *partitions_[partition_for_key(key)];
    return update_in_partition(part, key, new_value);
}

IndexStatus PartitionedBPlusTree::insert(Key key, Value value) {
    if (implementation_status() != ImplementationStatus::Implemented) {
        return IndexStatus::NotImplemented;
    }

    auto& slot = metrics_.local_slot();
    AlignedThreadMetricsSlot::add_relaxed(slot.write_operations, 1ULL);

    Partition& part = *partitions_[partition_for_key(key)];
    return insert_in_partition(part, key, value);
}

IndexStatus PartitionedBPlusTree::range_scan(
    Key start_key,
    std::size_t scan_count,
    std::vector<KeyValue>& results_out
) const {
    results_out.clear();
    if (implementation_status() != ImplementationStatus::Implemented) {
        return IndexStatus::NotImplemented;
    }

    auto& slot = metrics_.local_slot();
    AlignedThreadMetricsSlot::add_relaxed(slot.read_operations, 1ULL);

    if (scan_count == 0) {
        return IndexStatus::Ok;
    }

    results_out.reserve(scan_count);
    const std::size_t start_part = partition_for_key(start_key);
    switch (config_.lock_mode) {
        case LockMode::PessimisticRW:
            return range_scan_rw(start_part, start_key, scan_count, results_out);
        case LockMode::OptimisticVersion:
            return range_scan_optimistic(start_part, start_key, scan_count, results_out);
        case LockMode::McsExclusive:
            return range_scan_mcs(start_part, start_key, scan_count, results_out);
        case LockMode::OpalHybrid:
        case LockMode::AdaptiveExtension:
            break;
    }
    return IndexStatus::NotImplemented;
}

IndexStatus PartitionedBPlusTree::bulk_load(std::span<const KeyValue> sorted_entries) {
    if (implementation_status() != ImplementationStatus::Implemented) {
        return IndexStatus::NotImplemented;
    }

    for (std::size_t i = 1; i < sorted_entries.size(); ++i) {
        if (sorted_entries[i].key <= sorted_entries[i - 1].key) {
            return IndexStatus::InvalidArgument;
        }
    }

    // Acquire exclusive locks across all partitions in strictly ascending order.
    std::deque<RwLock::ExclusiveGuard> rw_guards;
    std::deque<VersionedLock::WriteGuard> ver_guards;
    std::deque<McsQNode> mcs_nodes;
    std::deque<McsLock::McsGuard> mcs_guards;

    for (auto& part_ptr : partitions_) {
        switch (config_.lock_mode) {
            case LockMode::PessimisticRW:
                rw_guards.emplace_back(part_ptr->rw_lock);
                break;
            case LockMode::OptimisticVersion:
                ver_guards.emplace_back(part_ptr->versioned_lock);
                break;
            case LockMode::McsExclusive:
                mcs_nodes.emplace_back();
                mcs_guards.emplace_back(part_ptr->mcs_lock, mcs_nodes.back());
                break;
            case LockMode::OpalHybrid:
            case LockMode::AdaptiveExtension:
                return IndexStatus::NotImplemented;
        }
    }

    std::size_t cursor = 0;
    for (std::size_t p = 0; p < partitions_.size(); ++p) {
        const std::size_t start = cursor;
        while (cursor < sorted_entries.size() && partition_for_key(sorted_entries[cursor].key) == p) {
            ++cursor;
        }
        rebuild_partition_locked(*partitions_[p], sorted_entries.subspan(start, cursor - start));
    }

    return IndexStatus::Ok;
}

IndexStatus PartitionedBPlusTree::get_rw(Partition& part, Key key, Value& value_out) const {
    auto& slot = metrics_.local_slot();
    const auto start = config_.measure_lock_wait_time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    RwLock::SharedGuard guard(part.rw_lock);
    AlignedThreadMetricsSlot::add_relaxed(slot.rw_shared_acquisitions, 1ULL);
    if (config_.measure_lock_wait_time) {
        AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
        AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
    }
    return get_in_locked_partition(part, key, value_out, config_.leaf_capacity, config_.internal_capacity);
}

IndexStatus PartitionedBPlusTree::get_mcs(Partition& part, Key key, Value& value_out) const {
    auto& slot = metrics_.local_slot();
    McsQNode qnode;
    const auto start = config_.measure_lock_wait_time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    McsLock::McsGuard guard(part.mcs_lock, qnode);
    AlignedThreadMetricsSlot::add_relaxed(slot.mcs_acquisitions, 1ULL);
    if (config_.measure_lock_wait_time) {
        AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
        AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
    }
    return get_in_locked_partition(part, key, value_out, config_.leaf_capacity, config_.internal_capacity);
}

IndexStatus PartitionedBPlusTree::get_optimistic(Partition& part, Key key, Value& value_out) const {
    auto& slot = metrics_.local_slot();
    const std::uint32_t max_retries = config_.optimistic_max_retries;

    for (std::uint32_t attempt = 0; attempt <= max_retries; ++attempt) {
        AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_attempts, 1ULL);
        if (attempt > 0) {
            AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_retries, 1ULL);
            cpu_relax();
        }

        const auto token_opt = part.versioned_lock.try_begin_read();
        if (!token_opt.has_value()) {
            AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_validations_failed, 1ULL);
            continue;
        }
        const VersionToken token = *token_opt;

        const NodeBase* cur = part.root.load(std::memory_order_acquire);
        std::size_t depth = 0;
        bool aborted = false;

        while (cur != nullptr && !cur->is_leaf) {
            if (depth >= kMaxTraversalDepth) {
                aborted = true;
                break;
            }
            const auto* internal = static_cast<const InternalNode*>(cur);
            const std::size_t idx = find_child_index(internal, key, config_.internal_capacity);
            const NodeBase* next = internal->children[idx].load(std::memory_order_acquire);
            if (!part.versioned_lock.validate_read(token) || next == nullptr) {
                aborted = true;
                break;
            }
            cur = next;
            ++depth;
        }

        if (aborted || cur == nullptr || !cur->is_leaf) {
            AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_validations_failed, 1ULL);
            continue;
        }

        const auto* leaf = static_cast<const LeafNode*>(cur);
        const std::size_t cnt = std::min<std::size_t>(
            leaf->count.load(std::memory_order_acquire),
            config_.leaf_capacity
        );
        const std::size_t pos = lower_bound_leaf(leaf, key, config_.leaf_capacity);

        bool found = false;
        Value candidate_val = 0;
        if (pos < cnt && leaf->keys[pos].load(std::memory_order_acquire) == key) {
            found = true;
            candidate_val = leaf->values[pos].load(std::memory_order_acquire);
        }

        if (!part.versioned_lock.validate_read(token)) {
            AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_validations_failed, 1ULL);
            continue;
        }

        AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_validations_succeeded, 1ULL);
        value_out = found ? candidate_val : 0;
        return found ? IndexStatus::Ok : IndexStatus::NotFound;
    }

    // Fallback to shared lock on retry exhaustion to ensure progress and prevent stale reads.
    AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_fallbacks, 1ULL);
    const auto start = config_.measure_lock_wait_time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    VersionedLock::FallbackReadGuard fallback_guard(part.versioned_lock);
    if (config_.measure_lock_wait_time) {
        AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
        AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
    }
    return get_in_locked_partition(part, key, value_out, config_.leaf_capacity, config_.internal_capacity);
}

IndexStatus PartitionedBPlusTree::update_in_partition(Partition& part, Key key, Value new_value) {
    auto& slot = metrics_.local_slot();
    const auto start = config_.measure_lock_wait_time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};

    switch (config_.lock_mode) {
        case LockMode::PessimisticRW: {
            RwLock::ExclusiveGuard guard(part.rw_lock);
            AlignedThreadMetricsSlot::add_relaxed(slot.rw_exclusive_acquisitions, 1ULL);
            if (config_.measure_lock_wait_time) {
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
            }
            return update_in_locked_partition(part, key, new_value, config_.leaf_capacity, config_.internal_capacity);
        }
        case LockMode::OptimisticVersion: {
            VersionedLock::WriteGuard guard(part.versioned_lock);
            if (config_.measure_lock_wait_time) {
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
            }
            return update_in_locked_partition(part, key, new_value, config_.leaf_capacity, config_.internal_capacity);
        }
        case LockMode::McsExclusive: {
            McsQNode qnode;
            McsLock::McsGuard guard(part.mcs_lock, qnode);
            AlignedThreadMetricsSlot::add_relaxed(slot.mcs_acquisitions, 1ULL);
            if (config_.measure_lock_wait_time) {
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
            }
            return update_in_locked_partition(part, key, new_value, config_.leaf_capacity, config_.internal_capacity);
        }
        case LockMode::OpalHybrid:
        case LockMode::AdaptiveExtension:
            break;
    }
    return IndexStatus::NotImplemented;
}

IndexStatus PartitionedBPlusTree::insert_in_partition(Partition& part, Key key, Value value) {
    auto& slot = metrics_.local_slot();
    const auto start = config_.measure_lock_wait_time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};

    switch (config_.lock_mode) {
        case LockMode::PessimisticRW: {
            RwLock::ExclusiveGuard guard(part.rw_lock);
            AlignedThreadMetricsSlot::add_relaxed(slot.rw_exclusive_acquisitions, 1ULL);
            if (config_.measure_lock_wait_time) {
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
            }
            return insert_in_locked_partition(part, key, value, config_.leaf_capacity, config_.internal_capacity);
        }
        case LockMode::OptimisticVersion: {
            VersionedLock::WriteGuard guard(part.versioned_lock);
            if (config_.measure_lock_wait_time) {
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
            }
            return insert_in_locked_partition(part, key, value, config_.leaf_capacity, config_.internal_capacity);
        }
        case LockMode::McsExclusive: {
            McsQNode qnode;
            McsLock::McsGuard guard(part.mcs_lock, qnode);
            AlignedThreadMetricsSlot::add_relaxed(slot.mcs_acquisitions, 1ULL);
            if (config_.measure_lock_wait_time) {
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
            }
            return insert_in_locked_partition(part, key, value, config_.leaf_capacity, config_.internal_capacity);
        }
        case LockMode::OpalHybrid:
        case LockMode::AdaptiveExtension:
            break;
    }
    return IndexStatus::NotImplemented;
}

IndexStatus PartitionedBPlusTree::range_scan_rw(
    std::size_t start_part,
    Key start_key,
    std::size_t scan_count,
    std::vector<KeyValue>& results_out
) const {
    auto& slot = metrics_.local_slot();
    std::deque<RwLock::SharedGuard> guards;

    // Acquire partition locks in strictly ascending partition order to prevent deadlocks
    // while maintaining a consistent multi-partition snapshot.
    for (std::size_t p = start_part; p < partitions_.size() && results_out.size() < scan_count; ++p) {
        const auto start = config_.measure_lock_wait_time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        guards.emplace_back(partitions_[p]->rw_lock);
        AlignedThreadMetricsSlot::add_relaxed(slot.rw_shared_acquisitions, 1ULL);
        if (config_.measure_lock_wait_time) {
            AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
            AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
        }
        scan_locked_partition(
            *partitions_[p],
            start_key,
            scan_count,
            config_.leaf_capacity,
            config_.internal_capacity,
            results_out
        );
    }
    return IndexStatus::Ok;
}

IndexStatus PartitionedBPlusTree::range_scan_mcs(
    std::size_t start_part,
    Key start_key,
    std::size_t scan_count,
    std::vector<KeyValue>& results_out
) const {
    auto& slot = metrics_.local_slot();
    std::deque<McsQNode> qnodes;
    std::deque<McsLock::McsGuard> guards;

    for (std::size_t p = start_part; p < partitions_.size() && results_out.size() < scan_count; ++p) {
        const auto start = config_.measure_lock_wait_time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        qnodes.emplace_back();
        guards.emplace_back(partitions_[p]->mcs_lock, qnodes.back());
        AlignedThreadMetricsSlot::add_relaxed(slot.mcs_acquisitions, 1ULL);
        if (config_.measure_lock_wait_time) {
            AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
            AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
        }
        scan_locked_partition(
            *partitions_[p],
            start_key,
            scan_count,
            config_.leaf_capacity,
            config_.internal_capacity,
            results_out
        );
    }
    return IndexStatus::Ok;
}

IndexStatus PartitionedBPlusTree::range_scan_optimistic(
    std::size_t start_part,
    Key start_key,
    std::size_t scan_count,
    std::vector<KeyValue>& results_out
) const {
    auto& slot = metrics_.local_slot();
    const std::uint32_t max_retries = config_.optimistic_max_retries;

    struct TouchedPartition {
        std::size_t part_idx;
        VersionToken token;
    };

    std::vector<TouchedPartition> touched;
    std::vector<KeyValue> scratch;
    scratch.reserve(scan_count);

    for (std::uint32_t attempt = 0; attempt <= max_retries; ++attempt) {
        AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_attempts, 1ULL);
        if (attempt > 0) {
            AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_retries, 1ULL);
            cpu_relax();
        }

        scratch.clear();
        touched.clear();
        bool aborted = false;

        for (std::size_t p = start_part; p < partitions_.size() && scratch.size() < scan_count; ++p) {
            const Partition& part = *partitions_[p];
            const auto token_opt = part.versioned_lock.try_begin_read();
            if (!token_opt.has_value()) {
                aborted = true;
                break;
            }
            const VersionToken token = *token_opt;
            touched.push_back(TouchedPartition{.part_idx = p, .token = token});

            const NodeBase* cur = part.root.load(std::memory_order_acquire);
            std::size_t depth = 0;
            while (cur != nullptr && !cur->is_leaf) {
                if (depth >= kMaxTraversalDepth) {
                    aborted = true;
                    break;
                }
                const auto* internal = static_cast<const InternalNode*>(cur);
                const std::size_t idx = find_child_index(internal, start_key, config_.internal_capacity);
                const NodeBase* next = internal->children[idx].load(std::memory_order_acquire);
                if (!part.versioned_lock.validate_read(token) || next == nullptr) {
                    aborted = true;
                    break;
                }
                cur = next;
                ++depth;
            }
            if (aborted || cur == nullptr || !cur->is_leaf) {
                aborted = true;
                break;
            }

            const auto* leaf = static_cast<const LeafNode*>(cur);
            std::size_t pos = lower_bound_leaf(leaf, start_key, config_.leaf_capacity);
            std::size_t leaf_hops = 0;
            const std::size_t max_hops = part.leaf_count.load(std::memory_order_acquire) + 4;

            while (leaf != nullptr && scratch.size() < scan_count) {
                if (leaf_hops++ > max_hops) {
                    aborted = true;
                    break;
                }
                const std::size_t cnt = std::min<std::size_t>(
                    leaf->count.load(std::memory_order_acquire),
                    config_.leaf_capacity
                );
                while (pos < cnt && scratch.size() < scan_count) {
                    const Key k = leaf->keys[pos].load(std::memory_order_acquire);
                    const Value v = leaf->values[pos].load(std::memory_order_acquire);
                    if (k >= start_key) {
                        scratch.push_back(KeyValue{.key = k, .value = v});
                    }
                    ++pos;
                }
                const LeafNode* next = leaf->next_leaf.load(std::memory_order_acquire);
                if (!part.versioned_lock.validate_read(token)) {
                    aborted = true;
                    break;
                }
                leaf = next;
                pos = 0;
            }
            if (aborted) {
                break;
            }
        }

        if (!aborted) {
            // Re-validate all touched partitions to preserve atomic cross-partition snapshot semantics.
            for (const auto& tp : touched) {
                if (!partitions_[tp.part_idx]->versioned_lock.validate_read(tp.token)) {
                    aborted = true;
                    break;
                }
            }
        }

        if (!aborted) {
            AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_validations_succeeded, 1ULL);
            results_out = std::move(scratch);
            return IndexStatus::Ok;
        }
        AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_validations_failed, 1ULL);
    }

    // Fallback to ascending shared-locked cross-partition scan.
    AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_fallbacks, 1ULL);
    results_out.clear();
    std::deque<VersionedLock::FallbackReadGuard> fallback_guards;
    for (std::size_t p = start_part; p < partitions_.size() && results_out.size() < scan_count; ++p) {
        const auto start = config_.measure_lock_wait_time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        fallback_guards.emplace_back(partitions_[p]->versioned_lock);
        if (config_.measure_lock_wait_time) {
            AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
            AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
        }
        scan_locked_partition(
            *partitions_[p],
            start_key,
            scan_count,
            config_.leaf_capacity,
            config_.internal_capacity,
            results_out
        );
    }
    return IndexStatus::Ok;
}

void PartitionedBPlusTree::rebuild_partition_locked(Partition& part, std::span<const KeyValue> entries) {
    part.arena.clear();
    part.leaf_count.store(0, std::memory_order_relaxed);
    part.internal_count.store(0, std::memory_order_relaxed);
    part.key_count.store(entries.size(), std::memory_order_release);

    if (entries.empty()) {
        LeafNode* empty_root = part.allocate_leaf(config_.leaf_capacity);
        part.root.store(empty_root, std::memory_order_release);
        part.tree_height.store(1, std::memory_order_release);
        return;
    }

    struct LevelEntry {
        NodeBase* node{nullptr};
        Key min_key{0};
    };

    const std::size_t leaf_cap = config_.leaf_capacity;
    std::vector<std::size_t> leaf_sizes;
    for (std::size_t offset = 0; offset < entries.size(); offset += leaf_cap) {
        leaf_sizes.push_back(std::min(leaf_cap, entries.size() - offset));
    }
    if (leaf_sizes.size() >= 2 && leaf_sizes.back() < (leaf_cap / 2)) {
        const std::size_t combined = leaf_sizes[leaf_sizes.size() - 2] + leaf_sizes.back();
        leaf_sizes[leaf_sizes.size() - 2] = combined / 2;
        leaf_sizes.back() = combined - (combined / 2);
    }

    std::vector<LevelEntry> current_level;
    current_level.reserve(leaf_sizes.size());

    std::size_t offset = 0;
    LeafNode* prev_leaf = nullptr;
    for (const std::size_t sz : leaf_sizes) {
        LeafNode* leaf = part.allocate_leaf(leaf_cap);
        for (std::size_t i = 0; i < sz; ++i) {
            leaf->keys[i].store(entries[offset + i].key, std::memory_order_release);
            leaf->values[i].store(entries[offset + i].value, std::memory_order_release);
        }
        leaf->count.store(static_cast<std::uint32_t>(sz), std::memory_order_release);
        if (prev_leaf != nullptr) {
            prev_leaf->next_leaf.store(leaf, std::memory_order_release);
        }
        prev_leaf = leaf;
        current_level.push_back(LevelEntry{.node = leaf, .min_key = entries[offset].key});
        offset += sz;
    }

    std::size_t height = 1;
    const std::size_t max_children = config_.internal_capacity + 1;

    while (current_level.size() > 1) {
        ++height;
        std::vector<std::size_t> group_sizes;
        for (std::size_t idx = 0; idx < current_level.size(); idx += max_children) {
            group_sizes.push_back(std::min(max_children, current_level.size() - idx));
        }
        if (group_sizes.size() >= 2 && group_sizes.back() < 2) {
            const std::size_t combined = group_sizes[group_sizes.size() - 2] + group_sizes.back();
            group_sizes[group_sizes.size() - 2] = combined / 2;
            group_sizes.back() = combined - (combined / 2);
        }

        std::vector<LevelEntry> next_level;
        next_level.reserve(group_sizes.size());
        std::size_t child_offset = 0;
        for (const std::size_t gsz : group_sizes) {
            InternalNode* internal = part.allocate_internal(config_.internal_capacity);
            for (std::size_t c = 0; c < gsz; ++c) {
                internal->children[c].store(current_level[child_offset + c].node, std::memory_order_release);
                if (c > 0) {
                    internal->keys[c - 1].store(
                        current_level[child_offset + c].min_key,
                        std::memory_order_release
                    );
                }
            }
            internal->count.store(static_cast<std::uint32_t>(gsz - 1), std::memory_order_release);
            next_level.push_back(LevelEntry{
                .node = internal,
                .min_key = current_level[child_offset].min_key,
            });
            child_offset += gsz;
        }
        current_level = std::move(next_level);
    }

    part.root.store(current_level[0].node, std::memory_order_release);
    part.tree_height.store(height, std::memory_order_release);
}

IndexStats PartitionedBPlusTree::stats() const {
    IndexStats total{};
    total.partition_count = config_.partition_count;

    for (const auto& part_ptr : partitions_) {
        total.key_count += part_ptr->key_count.load(std::memory_order_acquire);
        total.leaf_nodes += part_ptr->leaf_count.load(std::memory_order_acquire);
        total.internal_nodes += part_ptr->internal_count.load(std::memory_order_acquire);
        total.tree_height = std::max(total.tree_height, part_ptr->tree_height.load(std::memory_order_acquire));
    }
    return total;
}

IndexMetricsSnapshot PartitionedBPlusTree::collect_metrics() const {
    return metrics_.snapshot();
}

void PartitionedBPlusTree::reset_metrics() {
    metrics_.reset();
}

bool PartitionedBPlusTree::verify_partition_unlocked(
    const Partition& part,
    std::size_t partition_idx,
    std::string* error_out
) const {
    auto fail = [&](std::string msg) {
        if (error_out != nullptr) {
            *error_out = std::move(msg);
        }
        return false;
    };

    const NodeBase* root = part.root.load(std::memory_order_acquire);
    if (root == nullptr) {
        return fail("Partition root is null");
    }

    const std::size_t expected_height = part.tree_height.load(std::memory_order_acquire);
    const std::size_t expected_keys = part.key_count.load(std::memory_order_acquire);
    std::size_t observed_keys = 0;
    std::size_t observed_leaves = 0;
    std::size_t observed_internals = 0;
    const LeafNode* first_leaf = nullptr;
    const LeafNode* expected_prev_next = nullptr;

    struct SubtreeCheck {
        bool ok{false};
        Key min_key{0};
        Key max_key{0};
    };

    auto dfs = [&](auto& self, const NodeBase* node, std::size_t depth) -> SubtreeCheck {
        if (node == nullptr) {
            fail("Null node encountered during invariant check");
            return SubtreeCheck{};
        }
        const std::size_t cnt = node->count.load(std::memory_order_acquire);

        if (node->is_leaf) {
            if (depth != expected_height) {
                fail("Leaf depth mismatch");
                return SubtreeCheck{};
            }
            ++observed_leaves;
            const auto* leaf = static_cast<const LeafNode*>(node);
            if (cnt > config_.leaf_capacity) {
                fail("Leaf exceeds leaf_capacity");
                return SubtreeCheck{};
            }
            if (cnt == 0) {
                if (node != root || expected_keys != 0) {
                    fail("Non-root or non-empty tree has empty leaf");
                    return SubtreeCheck{};
                }
                first_leaf = leaf;
                return SubtreeCheck{.ok = true, .min_key = 0, .max_key = 0};
            }

            if (first_leaf == nullptr) {
                first_leaf = leaf;
            } else if (expected_prev_next != leaf) {
                fail("Leaf sibling next_leaf pointer mismatch");
                return SubtreeCheck{};
            }
            expected_prev_next = leaf->next_leaf.load(std::memory_order_acquire);

            Key prev_k = leaf->keys[0].load(std::memory_order_acquire);
            if (partition_for_key(prev_k) != partition_idx) {
                fail("Key routed to wrong partition");
                return SubtreeCheck{};
            }
            for (std::size_t i = 1; i < cnt; ++i) {
                const Key cur_k = leaf->keys[i].load(std::memory_order_acquire);
                if (cur_k <= prev_k) {
                    fail("Leaf keys are not strictly ascending");
                    return SubtreeCheck{};
                }
                if (partition_for_key(cur_k) != partition_idx) {
                    fail("Key routed to wrong partition");
                    return SubtreeCheck{};
                }
                prev_k = cur_k;
            }
            observed_keys += cnt;
            return SubtreeCheck{
                .ok = true,
                .min_key = leaf->keys[0].load(std::memory_order_acquire),
                .max_key = prev_k,
            };
        }

        if (depth >= expected_height) {
            fail("Internal node depth exceeds tree height");
            return SubtreeCheck{};
        }
        ++observed_internals;
        const auto* internal = static_cast<const InternalNode*>(node);
        if (cnt == 0 || cnt > config_.internal_capacity) {
            fail("Internal node key count out of bounds");
            return SubtreeCheck{};
        }

        SubtreeCheck prev_child = self(self, internal->children[0].load(std::memory_order_acquire), depth + 1);
        if (!prev_child.ok) {
            return SubtreeCheck{};
        }
        const Key subtree_min = prev_child.min_key;

        for (std::size_t i = 0; i < cnt; ++i) {
            const Key sep = internal->keys[i].load(std::memory_order_acquire);
            if (prev_child.max_key >= sep) {
                fail("Left child max_key >= separator key");
                return SubtreeCheck{};
            }
            SubtreeCheck next_child = self(self, internal->children[i + 1].load(std::memory_order_acquire), depth + 1);
            if (!next_child.ok) {
                return SubtreeCheck{};
            }
            if (next_child.min_key < sep) {
                fail("Right child min_key < separator key");
                return SubtreeCheck{};
            }
            prev_child = next_child;
        }
        return SubtreeCheck{.ok = true, .min_key = subtree_min, .max_key = prev_child.max_key};
    };

    const SubtreeCheck top = dfs(dfs, root, 1);
    if (!top.ok) {
        return false;
    }
    if (expected_keys > 0 && expected_prev_next != nullptr) {
        return fail("Last leaf next_leaf is not null");
    }
    if (observed_keys != expected_keys) {
        return fail("Partition key_count mismatch");
    }
    if (observed_leaves != part.leaf_count.load(std::memory_order_acquire)) {
        return fail("Partition leaf_count mismatch");
    }
    if (observed_internals != part.internal_count.load(std::memory_order_acquire)) {
        return fail("Partition internal_count mismatch");
    }
    return true;
}

bool PartitionedBPlusTree::verify_invariants(std::string* error_out) const {
    if (implementation_status() != ImplementationStatus::Implemented) {
        return true;
    }

    std::deque<RwLock::SharedGuard> rw_guards;
    std::deque<VersionedLock::FallbackReadGuard> ver_guards;
    std::deque<McsQNode> mcs_nodes;
    std::deque<McsLock::McsGuard> mcs_guards;

    for (const auto& part_ptr : partitions_) {
        switch (config_.lock_mode) {
            case LockMode::PessimisticRW:
                rw_guards.emplace_back(part_ptr->rw_lock);
                break;
            case LockMode::OptimisticVersion:
                ver_guards.emplace_back(part_ptr->versioned_lock);
                break;
            case LockMode::McsExclusive:
                mcs_nodes.emplace_back();
                mcs_guards.emplace_back(part_ptr->mcs_lock, mcs_nodes.back());
                break;
            case LockMode::OpalHybrid:
            case LockMode::AdaptiveExtension:
                return true;
        }
    }

    for (std::size_t p = 0; p < partitions_.size(); ++p) {
        if (!verify_partition_unlocked(*partitions_[p], p, error_out)) {
            return false;
        }
    }
    return true;
}

}  // namespace opallock
