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

struct SplitCounters {
    std::uint64_t leaf_splits{0};
    std::uint64_t internal_splits{0};
    std::uint64_t root_splits{0};
};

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
    OpalHybridLock opal_lock;

    std::atomic<NodeBase*> root{nullptr};
    std::atomic<std::size_t> key_count{0};
    std::atomic<std::size_t> tree_height{1};
    std::atomic<std::size_t> leaf_count{0};
    std::atomic<std::size_t> internal_count{0};

    std::vector<std::unique_ptr<NodeBase>> arena;

    explicit Partition(BatcherConfig batch_cfg)
        : opal_lock(batch_cfg, this) {}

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

/// Attempt non-structural leaf insert without acquiring the MCS SMO lock.
/// Returns `RetryExhausted` when the leaf is already full and requires a split.
[[nodiscard]] IndexStatus try_insert_without_split(
    PartitionedBPlusTree::Partition& part,
    Key key,
    Value value,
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
        return IndexStatus::InvalidArgument;
    }

    const std::size_t cnt = leaf->count.load(std::memory_order_relaxed);
    const std::size_t pos = lower_bound_leaf(leaf, key, leaf_cap);
    if (pos < cnt && leaf->keys[pos].load(std::memory_order_relaxed) == key) {
        return IndexStatus::AlreadyExists;
    }
    if (cnt >= leaf_cap) {
        return IndexStatus::RetryExhausted;  // Needs SMO split escalation.
    }

    for (std::size_t i = cnt; i > pos; --i) {
        leaf->keys[i].store(leaf->keys[i - 1].load(std::memory_order_relaxed), std::memory_order_release);
        leaf->values[i].store(leaf->values[i - 1].load(std::memory_order_relaxed), std::memory_order_release);
    }
    leaf->keys[pos].store(key, std::memory_order_release);
    leaf->values[pos].store(value, std::memory_order_release);
    leaf->count.store(static_cast<std::uint32_t>(cnt + 1), std::memory_order_release);
    part.key_count.store(part.key_count.load(std::memory_order_relaxed) + 1, std::memory_order_release);
    return IndexStatus::Ok;
}

[[nodiscard]] IndexStatus insert_in_locked_partition(
    PartitionedBPlusTree::Partition& part,
    Key key,
    Value value,
    std::size_t leaf_cap,
    std::size_t internal_cap,
    SplitCounters* splits_out = nullptr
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
    if (splits_out != nullptr) {
        ++splits_out->leaf_splits;
    }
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

        if (splits_out != nullptr) {
            ++splits_out->internal_splits;
        }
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
    if (splits_out != nullptr) {
        ++splits_out->root_splits;
    }
    InternalNode* new_root = part.allocate_internal(internal_cap);
    new_root->keys[0].store(promoted_key, std::memory_order_release);
    new_root->children[0].store(left_child, std::memory_order_release);
    new_root->children[1].store(right_child, std::memory_order_release);
    new_root->count.store(1U, std::memory_order_release);
    part.root.store(new_root, std::memory_order_release);
    part.tree_height.store(part.tree_height.load(std::memory_order_relaxed) + 1, std::memory_order_release);
    return IndexStatus::Ok;
}

struct OpalUpdateContext {
    Key key{0};
    Value new_value{0};
    std::size_t leaf_cap{64};
    std::size_t internal_cap{64};
    IndexStatus result{IndexStatus::NotFound};
};

void apply_opal_update_fn(void* node_payload, void* task_context) noexcept {
    auto* part = static_cast<PartitionedBPlusTree::Partition*>(node_payload);
    auto* ctx = static_cast<OpalUpdateContext*>(task_context);
    if (part == nullptr || ctx == nullptr) {
        return;
    }
    ctx->result = update_in_locked_partition(*part, ctx->key, ctx->new_value, ctx->leaf_cap, ctx->internal_cap);
}

template <typename LockT>
[[nodiscard]] IndexStatus get_optimistic_with_lock(
    const PartitionedBPlusTree::Partition& part,
    const LockT& lock,
    Key key,
    Value& value_out,
    std::size_t leaf_cap,
    std::size_t internal_cap,
    std::uint32_t max_retries,
    bool measure_wait,
    AlignedThreadMetricsSlot& slot
) {
    for (std::uint32_t attempt = 0; attempt <= max_retries; ++attempt) {
        AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_attempts, 1ULL);
        if (attempt > 0) {
            AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_retries, 1ULL);
            cpu_relax();
        }

        const auto token_opt = lock.try_begin_read();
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
            const std::size_t idx = find_child_index(internal, key, internal_cap);
            const NodeBase* next = internal->children[idx].load(std::memory_order_acquire);
            if (!lock.validate_read(token) || next == nullptr) {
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
            leaf_cap
        );
        const std::size_t pos = lower_bound_leaf(leaf, key, leaf_cap);

        bool found = false;
        Value candidate_val = 0;
        if (pos < cnt && leaf->keys[pos].load(std::memory_order_acquire) == key) {
            found = true;
            candidate_val = leaf->values[pos].load(std::memory_order_acquire);
        }

        if (!lock.validate_read(token)) {
            AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_validations_failed, 1ULL);
            continue;
        }

        AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_validations_succeeded, 1ULL);
        value_out = found ? candidate_val : 0;
        return found ? IndexStatus::Ok : IndexStatus::NotFound;
    }

    AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_fallbacks, 1ULL);
    const auto start = measure_wait ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    typename LockT::FallbackReadGuard fallback_guard(lock);
    if (measure_wait) {
        AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
        AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
    }
    return get_in_locked_partition(part, key, value_out, leaf_cap, internal_cap);
}

template <typename LockT, typename GetLockFn>
[[nodiscard]] IndexStatus range_scan_optimistic_with_lock(
    const std::vector<std::unique_ptr<PartitionedBPlusTree::Partition>>& partitions,
    GetLockFn get_lock,
    std::size_t start_part,
    Key start_key,
    std::size_t scan_count,
    std::size_t leaf_cap,
    std::size_t internal_cap,
    std::uint32_t max_retries,
    bool measure_wait,
    AlignedThreadMetricsSlot& slot,
    std::vector<KeyValue>& results_out
) {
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

        for (std::size_t p = start_part; p < partitions.size() && scratch.size() < scan_count; ++p) {
            const auto& part = *partitions[p];
            const LockT& lock = get_lock(part);
            const auto token_opt = lock.try_begin_read();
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
                const std::size_t idx = find_child_index(internal, start_key, internal_cap);
                const NodeBase* next = internal->children[idx].load(std::memory_order_acquire);
                if (!lock.validate_read(token) || next == nullptr) {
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
            std::size_t pos = lower_bound_leaf(leaf, start_key, leaf_cap);
            std::size_t leaf_hops = 0;
            const std::size_t max_hops = part.leaf_count.load(std::memory_order_acquire) + 4;

            while (leaf != nullptr && scratch.size() < scan_count) {
                if (leaf_hops++ > max_hops) {
                    aborted = true;
                    break;
                }
                const std::size_t cnt = std::min<std::size_t>(
                    leaf->count.load(std::memory_order_acquire),
                    leaf_cap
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
                if (!lock.validate_read(token)) {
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
            for (const auto& tp : touched) {
                if (!get_lock(*partitions[tp.part_idx]).validate_read(tp.token)) {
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

    AlignedThreadMetricsSlot::add_relaxed(slot.optimistic_fallbacks, 1ULL);
    results_out.clear();
    std::deque<typename LockT::FallbackReadGuard> fallback_guards;
    for (std::size_t p = start_part; p < partitions.size() && results_out.size() < scan_count; ++p) {
        const auto start = measure_wait ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        fallback_guards.emplace_back(get_lock(*partitions[p]));
        if (measure_wait) {
            AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
            AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
        }
        scan_locked_partition(*partitions[p], start_key, scan_count, leaf_cap, internal_cap, results_out);
    }
    return IndexStatus::Ok;
}

}  // namespace

PartitionedBPlusTree::PartitionedBPlusTree(PartitionedBPlusTreeConfig config)
    : config_(config),
      adaptive_controller_([&]() {
          AdaptiveControllerConfig ac = config_.adaptive_config;
          if (config_.lock_mode == LockMode::AdaptiveExtension) {
              ac.enabled = true;
          }
          return ac;
      }()) {
    if (!config_.is_valid()) {
        throw std::invalid_argument("Invalid PartitionedBPlusTreeConfig parameters");
    }

    const Key total_space = static_cast<Key>(config_.key_space_size);
    const Key parts = static_cast<Key>(config_.partition_count);
    partition_span_ = std::max<Key>(1ULL, total_space / parts);

    const BatcherConfig batch_cfg{
        .capacity = config_.opal_batch_capacity,
        .max_batch_size = config_.opal_max_batch_size,
    };

    partitions_.reserve(config_.partition_count);
    for (std::size_t i = 0; i < config_.partition_count; ++i) {
        auto part = std::make_unique<Partition>(batch_cfg);
        LeafNode* empty_root = part->allocate_leaf(config_.leaf_capacity);
        part->root.store(empty_root, std::memory_order_release);
        part->tree_height.store(1, std::memory_order_release);
        partitions_.push_back(std::move(part));
    }
}

PartitionedBPlusTree::~PartitionedBPlusTree() {
    for (auto& part : partitions_) {
        if (part) {
            part->opal_lock.shutdown();
        }
    }
}

ImplementationStatus PartitionedBPlusTree::implementation_status() const noexcept {
    switch (config_.lock_mode) {
        case LockMode::PessimisticRW:
        case LockMode::OptimisticVersion:
        case LockMode::McsExclusive:
        case LockMode::OpalHybrid:
        case LockMode::AdaptiveExtension:
            return ImplementationStatus::Implemented;
    }
    return ImplementationStatus::StubOnly;
}

std::size_t PartitionedBPlusTree::partition_for_key(Key key) const noexcept {
    const Key raw = key / partition_span_;
    const Key last = static_cast<Key>(config_.partition_count - 1);
    return static_cast<std::size_t>(std::min(raw, last));
}

void PartitionedBPlusTree::maybe_step_adaptive_controller() const {
    if (!adaptive_controller_.is_enabled()) {
        return;
    }
    const std::uint64_t interval =
        std::max<std::uint64_t>(1ULL, adaptive_controller_.config().evaluation_interval_ops);
    const std::uint64_t ops = adaptive_op_counter_.fetch_add(1ULL, std::memory_order_relaxed) + 1ULL;
    if ((ops % interval) != 0ULL) {
        return;
    }
    if (adaptive_eval_in_progress_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    const IndexMetricsSnapshot curr = metrics_.snapshot();
    std::size_t total_depth = 0;
    std::size_t total_cap = 0;
    for (const auto& part : partitions_) {
        total_depth += part->opal_lock.queue_depth();
        total_cap += part->opal_lock.queue_capacity();
    }
    const AdaptiveObservation obs = AdaptivePhaseController::compute_observation(
        adaptive_prev_snapshot_,
        curr,
        total_depth,
        total_cap
    );
    adaptive_prev_snapshot_ = curr;
    (void)adaptive_controller_.evaluate(obs);
    adaptive_eval_in_progress_.store(false, std::memory_order_release);
}

AdaptivePolicy PartitionedBPlusTree::adaptive_policy() const noexcept {
    return adaptive_controller_.current_policy_fast();
}

std::vector<AdaptiveTransitionEvent> PartitionedBPlusTree::adaptive_transition_history() const {
    return adaptive_controller_.transition_history();
}

IndexStatus PartitionedBPlusTree::get(Key key, Value& value_out) const {
    auto& slot = metrics_.local_slot();
    AlignedThreadMetricsSlot::add_relaxed(slot.read_operations, 1ULL);

    Partition& part = *partitions_[partition_for_key(key)];
    IndexStatus st = IndexStatus::NotImplemented;
    switch (config_.lock_mode) {
        case LockMode::PessimisticRW:
            st = get_rw(part, key, value_out);
            break;
        case LockMode::OptimisticVersion:
            st = get_optimistic(part, key, value_out);
            break;
        case LockMode::McsExclusive:
            st = get_mcs(part, key, value_out);
            break;
        case LockMode::OpalHybrid:
        case LockMode::AdaptiveExtension:
            st = get_opal(part, key, value_out);
            break;
    }
    maybe_step_adaptive_controller();
    return st;
}

IndexStatus PartitionedBPlusTree::update(Key key, Value new_value) {
    auto& slot = metrics_.local_slot();
    AlignedThreadMetricsSlot::add_relaxed(slot.write_operations, 1ULL);

    Partition& part = *partitions_[partition_for_key(key)];
    IndexStatus st = IndexStatus::NotImplemented;
    if (config_.lock_mode == LockMode::OpalHybrid || config_.lock_mode == LockMode::AdaptiveExtension) {
        st = update_opal(part, key, new_value);
    } else {
        st = update_in_partition(part, key, new_value);
    }
    maybe_step_adaptive_controller();
    return st;
}

IndexStatus PartitionedBPlusTree::insert(Key key, Value value) {
    auto& slot = metrics_.local_slot();
    AlignedThreadMetricsSlot::add_relaxed(slot.write_operations, 1ULL);

    Partition& part = *partitions_[partition_for_key(key)];
    IndexStatus st = IndexStatus::NotImplemented;
    if (config_.lock_mode == LockMode::OpalHybrid || config_.lock_mode == LockMode::AdaptiveExtension) {
        st = insert_opal(part, key, value);
    } else {
        st = insert_in_partition(part, key, value);
    }
    maybe_step_adaptive_controller();
    return st;
}

IndexStatus PartitionedBPlusTree::range_scan(
    Key start_key,
    std::size_t scan_count,
    std::vector<KeyValue>& results_out
) const {
    results_out.clear();

    auto& slot = metrics_.local_slot();
    AlignedThreadMetricsSlot::add_relaxed(slot.read_operations, 1ULL);

    if (scan_count == 0) {
        return IndexStatus::Ok;
    }

    results_out.reserve(scan_count);
    const std::size_t start_part = partition_for_key(start_key);
    IndexStatus st = IndexStatus::NotImplemented;
    switch (config_.lock_mode) {
        case LockMode::PessimisticRW:
            st = range_scan_rw(start_part, start_key, scan_count, results_out);
            break;
        case LockMode::OptimisticVersion:
            st = range_scan_optimistic(start_part, start_key, scan_count, results_out);
            break;
        case LockMode::McsExclusive:
            st = range_scan_mcs(start_part, start_key, scan_count, results_out);
            break;
        case LockMode::OpalHybrid:
        case LockMode::AdaptiveExtension:
            st = range_scan_opal(start_part, start_key, scan_count, results_out);
            break;
    }
    maybe_step_adaptive_controller();
    return st;
}

IndexStatus PartitionedBPlusTree::bulk_load(std::span<const KeyValue> sorted_entries) {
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
    std::deque<OpalHybridLock::SmoGuard> opal_guards;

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
                (void)part_ptr->opal_lock.flush_pending_updates();
                mcs_nodes.emplace_back();
                opal_guards.emplace_back(part_ptr->opal_lock, mcs_nodes.back());
                break;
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
    return get_optimistic_with_lock(
        part,
        part.versioned_lock,
        key,
        value_out,
        config_.leaf_capacity,
        config_.internal_capacity,
        config_.optimistic_max_retries,
        config_.measure_lock_wait_time,
        slot
    );
}

IndexStatus PartitionedBPlusTree::get_opal(Partition& part, Key key, Value& value_out) const {
    auto& slot = metrics_.local_slot();
    const std::uint32_t max_retries = adaptive_controller_.is_enabled()
        ? adaptive_controller_.current_policy_fast().optimistic_max_retries
        : config_.optimistic_max_retries;
    return get_optimistic_with_lock(
        part,
        part.opal_lock,
        key,
        value_out,
        config_.leaf_capacity,
        config_.internal_capacity,
        max_retries,
        config_.measure_lock_wait_time,
        slot
    );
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
            return update_opal(part, key, new_value);
    }
    return IndexStatus::NotImplemented;
}

IndexStatus PartitionedBPlusTree::update_opal(Partition& part, Key key, Value new_value) {
    auto& slot = metrics_.local_slot();

    OpalUpdateContext ctx{
        .key = key,
        .new_value = new_value,
        .leaf_cap = config_.leaf_capacity,
        .internal_cap = config_.internal_capacity,
        .result = IndexStatus::NotFound,
    };

    const UpdateBatchTask task{
        .apply_fn = &apply_opal_update_fn,
        .context = &ctx,
        .target_key = key,
        .new_value = new_value,
    };

    std::size_t batch_limit = config_.opal_max_batch_size;
    std::uint32_t backpressure = 0;
    if (adaptive_controller_.is_enabled()) {
        const AdaptivePolicy policy = adaptive_controller_.current_policy_fast();
        batch_limit = policy.target_batch_size;
        backpressure = policy.backpressure_spins;
    }

    AlignedThreadMetricsSlot::add_relaxed(slot.updates_submitted, 1ULL);
    BatchFlushTelemetry telemetry{};
    const bool ok = part.opal_lock.submit_update_and_wait(
        task,
        batch_limit,
        backpressure,
        &telemetry,
        config_.measure_lock_wait_time
    );

    if (telemetry.formed_batch) {
        AlignedThreadMetricsSlot::add_relaxed(slot.batches_formed, 1ULL);
        AlignedThreadMetricsSlot::add_relaxed(slot.updates_processed, telemetry.batch_size);
        AlignedThreadMetricsSlot::record_max_relaxed(slot.max_batch_size, telemetry.batch_size);
        if (config_.measure_lock_wait_time) {
            AlignedThreadMetricsSlot::add_relaxed(slot.batch_processing_ns, telemetry.processing_ns);
            AlignedThreadMetricsSlot::add_relaxed(slot.batch_processing_samples, 1ULL);
        }
    }
    if (config_.measure_lock_wait_time) {
        AlignedThreadMetricsSlot::add_relaxed(slot.batch_queue_wait_ns, telemetry.queue_wait_ns);
        AlignedThreadMetricsSlot::add_relaxed(slot.batch_queue_wait_samples, 1ULL);
    }

    if (!ok) {
        return IndexStatus::InvalidArgument;
    }
    return ctx.result;
}

IndexStatus PartitionedBPlusTree::insert_in_partition(Partition& part, Key key, Value value) {
    auto& slot = metrics_.local_slot();
    const auto start = config_.measure_lock_wait_time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    SplitCounters splits{};
    IndexStatus st = IndexStatus::NotImplemented;

    switch (config_.lock_mode) {
        case LockMode::PessimisticRW: {
            RwLock::ExclusiveGuard guard(part.rw_lock);
            AlignedThreadMetricsSlot::add_relaxed(slot.rw_exclusive_acquisitions, 1ULL);
            if (config_.measure_lock_wait_time) {
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
            }
            st = insert_in_locked_partition(part, key, value, config_.leaf_capacity, config_.internal_capacity, &splits);
            break;
        }
        case LockMode::OptimisticVersion: {
            VersionedLock::WriteGuard guard(part.versioned_lock);
            if (config_.measure_lock_wait_time) {
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
            }
            st = insert_in_locked_partition(part, key, value, config_.leaf_capacity, config_.internal_capacity, &splits);
            break;
        }
        case LockMode::McsExclusive: {
            McsQNode qnode;
            McsLock::McsGuard guard(part.mcs_lock, qnode);
            AlignedThreadMetricsSlot::add_relaxed(slot.mcs_acquisitions, 1ULL);
            if (config_.measure_lock_wait_time) {
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, elapsed_ns_since(start));
                AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
            }
            st = insert_in_locked_partition(part, key, value, config_.leaf_capacity, config_.internal_capacity, &splits);
            break;
        }
        case LockMode::OpalHybrid:
        case LockMode::AdaptiveExtension:
            return insert_opal(part, key, value);
    }

    if (splits.leaf_splits > 0) AlignedThreadMetricsSlot::add_relaxed(slot.leaf_splits, splits.leaf_splits);
    if (splits.internal_splits > 0) AlignedThreadMetricsSlot::add_relaxed(slot.internal_splits, splits.internal_splits);
    if (splits.root_splits > 0) AlignedThreadMetricsSlot::add_relaxed(slot.root_splits, splits.root_splits);
    return st;
}

IndexStatus PartitionedBPlusTree::insert_opal(Partition& part, Key key, Value value) {
    auto& slot = metrics_.local_slot();

    // Fast non-SMO path: if the target leaf has spare capacity, insert without
    // acquiring the MCS structural modification queue lock.
    {
        OpalHybridLock::NonSmoWriteGuard non_smo_guard(part.opal_lock);
        const IndexStatus fast_status =
            try_insert_without_split(part, key, value, config_.leaf_capacity, config_.internal_capacity);
        if (fast_status != IndexStatus::RetryExhausted) {
            return fast_status;
        }
    }

    // Overflow requires structural modification: escalate to FIFO MCS SmoGuard.
    McsQNode qnode;
    const auto wait_start = config_.measure_lock_wait_time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    OpalHybridLock::SmoGuard smo_guard(part.opal_lock, qnode);
    AlignedThreadMetricsSlot::add_relaxed(slot.mcs_acquisitions, 1ULL);
    if (config_.measure_lock_wait_time) {
        const std::uint64_t wait_ns = elapsed_ns_since(wait_start);
        AlignedThreadMetricsSlot::add_relaxed(slot.mcs_wait_ns, wait_ns);
        AlignedThreadMetricsSlot::add_relaxed(slot.mcs_wait_samples, 1ULL);
        AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_ns, wait_ns);
        AlignedThreadMetricsSlot::add_relaxed(slot.lock_wait_samples, 1ULL);
    }

    SplitCounters splits{};
    const IndexStatus st = insert_in_locked_partition(
        part, key, value, config_.leaf_capacity, config_.internal_capacity, &splits
    );
    if (splits.leaf_splits > 0) AlignedThreadMetricsSlot::add_relaxed(slot.leaf_splits, splits.leaf_splits);
    if (splits.internal_splits > 0) AlignedThreadMetricsSlot::add_relaxed(slot.internal_splits, splits.internal_splits);
    if (splits.root_splits > 0) AlignedThreadMetricsSlot::add_relaxed(slot.root_splits, splits.root_splits);
    return st;
}

IndexStatus PartitionedBPlusTree::range_scan_rw(
    std::size_t start_part,
    Key start_key,
    std::size_t scan_count,
    std::vector<KeyValue>& results_out
) const {
    auto& slot = metrics_.local_slot();
    std::deque<RwLock::SharedGuard> guards;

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
    return range_scan_optimistic_with_lock<VersionedLock>(
        partitions_,
        [](const Partition& part) -> const VersionedLock& { return part.versioned_lock; },
        start_part,
        start_key,
        scan_count,
        config_.leaf_capacity,
        config_.internal_capacity,
        config_.optimistic_max_retries,
        config_.measure_lock_wait_time,
        slot,
        results_out
    );
}

IndexStatus PartitionedBPlusTree::range_scan_opal(
    std::size_t start_part,
    Key start_key,
    std::size_t scan_count,
    std::vector<KeyValue>& results_out
) const {
    auto& slot = metrics_.local_slot();
    const std::uint32_t max_retries = adaptive_controller_.is_enabled()
        ? adaptive_controller_.current_policy_fast().optimistic_max_retries
        : config_.optimistic_max_retries;
    return range_scan_optimistic_with_lock<OpalHybridLock>(
        partitions_,
        [](const Partition& part) -> const OpalHybridLock& { return part.opal_lock; },
        start_part,
        start_key,
        scan_count,
        config_.leaf_capacity,
        config_.internal_capacity,
        max_retries,
        config_.measure_lock_wait_time,
        slot,
        results_out
    );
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
    IndexMetricsSnapshot snap = metrics_.snapshot();
    snap.adaptive = adaptive_controller_.metrics_snapshot();
    return snap;
}

void PartitionedBPlusTree::reset_metrics() {
    metrics_.reset();
    adaptive_controller_.reset();
    adaptive_prev_snapshot_ = IndexMetricsSnapshot{};
    adaptive_op_counter_.store(0, std::memory_order_relaxed);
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
    std::deque<RwLock::SharedGuard> rw_guards;
    std::deque<VersionedLock::FallbackReadGuard> ver_guards;
    std::deque<McsQNode> mcs_nodes;
    std::deque<McsLock::McsGuard> mcs_guards;
    std::deque<OpalHybridLock::FallbackReadGuard> opal_guards;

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
                opal_guards.emplace_back(part_ptr->opal_lock);
                break;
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
