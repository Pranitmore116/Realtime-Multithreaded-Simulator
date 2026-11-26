#include "common/types.hpp"
#include "index/bplus_tree.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numeric>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, std::string_view expr, int line) {
    if (!condition) {
        ++g_failures;
        std::cerr << "[FAIL] bptree_tests line " << line << ": " << expr << '\n';
    }
}

#define BPTREE_CHECK(cond) check_impl(static_cast<bool>(cond), #cond, __LINE__)

void verify_tree(const opallock::PartitionedBPlusTree& tree) {
    std::string err;
    if (!tree.verify_invariants(&err)) {
        ++g_failures;
        std::cerr << "[FAIL] invariant check failed: " << err << '\n';
    }
}

void run_functional_suite_for_mode(opallock::LockMode mode) {
    using namespace opallock;

    // 1. Empty index checks
    {
        PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
            .partition_count = 4,
            .leaf_capacity = 4,
            .internal_capacity = 4,
            .expected_initial_keys = 100,
            .lock_mode = mode,
            .key_space_size = 100,
        });
        Value out = 999;
        BPTREE_CHECK(tree.get(10, out) == IndexStatus::NotFound);
        BPTREE_CHECK(out == 0);
        BPTREE_CHECK(tree.update(10, 50) == IndexStatus::NotFound);

        std::vector<KeyValue> scan;
        BPTREE_CHECK(tree.range_scan(0, 10, scan) == IndexStatus::Ok);
        BPTREE_CHECK(scan.empty());
        BPTREE_CHECK(tree.stats().key_count == 0);
        verify_tree(tree);
    }

    // 2. Single key + duplicate insertion + update + missing lookup
    {
        PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
            .partition_count = 4,
            .leaf_capacity = 4,
            .internal_capacity = 4,
            .expected_initial_keys = 100,
            .lock_mode = mode,
            .key_space_size = 100,
        });
        BPTREE_CHECK(tree.insert(42, 420) == IndexStatus::Ok);
        BPTREE_CHECK(tree.insert(42, 999) == IndexStatus::AlreadyExists);

        Value val = 0;
        BPTREE_CHECK(tree.get(42, val) == IndexStatus::Ok);
        BPTREE_CHECK(val == 420);
        BPTREE_CHECK(tree.get(43, val) == IndexStatus::NotFound);

        BPTREE_CHECK(tree.update(42, 840) == IndexStatus::Ok);
        BPTREE_CHECK(tree.get(42, val) == IndexStatus::Ok);
        BPTREE_CHECK(val == 840);

        std::vector<KeyValue> scan;
        BPTREE_CHECK(tree.range_scan(0, 5, scan) == IndexStatus::Ok);
        BPTREE_CHECK(scan.size() == 1 && scan[0].key == 42 && scan[0].value == 840);
        BPTREE_CHECK(tree.range_scan(42, 0, scan) == IndexStatus::Ok);
        BPTREE_CHECK(scan.empty());
        verify_tree(tree);
    }

    // 3. Sequential insertion forcing leaf, internal, and root splits (height >= 3)
    {
        PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
            .partition_count = 4,
            .leaf_capacity = 4,
            .internal_capacity = 4,
            .expected_initial_keys = 400,
            .lock_mode = mode,
            .key_space_size = 400,
        });

        constexpr Key kCount = 400;
        for (Key k = 0; k < kCount; ++k) {
            BPTREE_CHECK(tree.insert(k, k * 10 + 1) == IndexStatus::Ok);
        }
        verify_tree(tree);

        const auto st = tree.stats();
        BPTREE_CHECK(st.key_count == kCount);
        BPTREE_CHECK(st.tree_height >= 3);
        BPTREE_CHECK(st.leaf_nodes > 1);
        BPTREE_CHECK(st.internal_nodes >= 1);

        for (Key k = 0; k < kCount; ++k) {
            Value v = 0;
            BPTREE_CHECK(tree.get(k, v) == IndexStatus::Ok);
            BPTREE_CHECK(v == k * 10 + 1);
        }

        // Cross-leaf & cross-partition range scan (partition_span = 100; scanning [85..124] crosses p0 -> p1).
        std::vector<KeyValue> scan;
        BPTREE_CHECK(tree.range_scan(85, 40, scan) == IndexStatus::Ok);
        BPTREE_CHECK(scan.size() == 40);
        for (std::size_t i = 0; i < scan.size(); ++i) {
            BPTREE_CHECK(scan[i].key == 85 + i);
            BPTREE_CHECK(scan[i].value == (85 + i) * 10 + 1);
        }
    }

    // 4. Deterministic random insertion, boundary keys, and sparse cross-partition scan
    {
        PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
            .partition_count = 8,
            .leaf_capacity = 6,
            .internal_capacity = 6,
            .expected_initial_keys = 800,
            .lock_mode = mode,
            .key_space_size = 800,
        });

        std::vector<Key> keys(600);
        std::iota(keys.begin(), keys.end(), 1ULL);
        std::mt19937_64 rng(20260201ULL);
        std::shuffle(keys.begin(), keys.end(), rng);

        for (const Key k : keys) {
            BPTREE_CHECK(tree.insert(k, k ^ 0xA5A5A5A5ULL) == IndexStatus::Ok);
        }

        // Boundary keys across 64-bit integer space.
        const Key boundary_keys[] = {
            0ULL,
            std::numeric_limits<Key>::max() - 1ULL,
            std::numeric_limits<Key>::max(),
        };
        for (const Key bk : boundary_keys) {
            BPTREE_CHECK(tree.insert(bk, bk) == IndexStatus::Ok);
        }
        verify_tree(tree);

        Value val = 0;
        for (const Key bk : boundary_keys) {
            BPTREE_CHECK(tree.get(bk, val) == IndexStatus::Ok && val == bk);
        }

        // Scan starting past 600 must skip empty partitions and still capture MAX-1, MAX.
        std::vector<KeyValue> tail_scan;
        BPTREE_CHECK(tree.range_scan(601, 10, tail_scan) == IndexStatus::Ok);
        BPTREE_CHECK(tail_scan.size() == 2);
        BPTREE_CHECK(tail_scan[0].key == std::numeric_limits<Key>::max() - 1ULL);
        BPTREE_CHECK(tail_scan[1].key == std::numeric_limits<Key>::max());
    }
}

void test_large_one_million_key_bulk_load() {
    using namespace opallock;

    constexpr std::size_t kOneMillion = 1'000'000;
    std::vector<KeyValue> entries;
    entries.reserve(kOneMillion);
    for (std::size_t i = 0; i < kOneMillion; ++i) {
        const Key k = static_cast<Key>(i * 2);
        entries.push_back(KeyValue{.key = k, .value = k + 7});
    }

    // Test bulk_load validation rejects unsorted inputs.
    {
        PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
            .partition_count = 16,
            .leaf_capacity = 64,
            .internal_capacity = 64,
            .expected_initial_keys = kOneMillion,
            .lock_mode = LockMode::PessimisticRW,
            .key_space_size = 2'000'000,
        });
        const KeyValue bad_entries[] = {{10, 1}, {5, 2}};
        BPTREE_CHECK(tree.bulk_load(bad_entries) == IndexStatus::InvalidArgument);
    }

    for (const LockMode mode : {
             LockMode::PessimisticRW,
             LockMode::OptimisticVersion,
             LockMode::McsExclusive,
             LockMode::OpalHybrid,
             LockMode::AdaptiveExtension,
         }) {
        PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
            .partition_count = 16,
            .leaf_capacity = 64,
            .internal_capacity = 64,
            .expected_initial_keys = kOneMillion,
            .lock_mode = mode,
            .key_space_size = 2'000'000,
        });

        BPTREE_CHECK(tree.bulk_load(entries) == IndexStatus::Ok);
        verify_tree(tree);
        BPTREE_CHECK(tree.stats().key_count == kOneMillion);

        // Probe keys across all 16 partitions.
        for (std::size_t probe = 0; probe < kOneMillion; probe += 12'345) {
            const Key k = static_cast<Key>(probe * 2);
            Value v = 0;
            BPTREE_CHECK(tree.get(k, v) == IndexStatus::Ok && v == k + 7);
        }

        // Cross-partition range scan across boundary 125000 (partition 0 -> partition 1).
        std::vector<KeyValue> scan;
        BPTREE_CHECK(tree.range_scan(124'980ULL, 30, scan) == IndexStatus::Ok);
        BPTREE_CHECK(scan.size() == 30);
        for (std::size_t i = 0; i < scan.size(); ++i) {
            const Key expected_k = 124'980ULL + static_cast<Key>(i * 2);
            BPTREE_CHECK(scan[i].key == expected_k);
            BPTREE_CHECK(scan[i].value == expected_k + 7);
        }

        // Insert a new odd key at boundary and update an existing key.
        BPTREE_CHECK(tree.insert(125'001ULL, 777'777ULL) == IndexStatus::Ok);
        BPTREE_CHECK(tree.update(125'000ULL, 888'888ULL) == IndexStatus::Ok);
        Value out = 0;
        BPTREE_CHECK(tree.get(125'001ULL, out) == IndexStatus::Ok && out == 777'777ULL);
        BPTREE_CHECK(tree.get(125'000ULL, out) == IndexStatus::Ok && out == 888'888ULL);
        BPTREE_CHECK(tree.stats().key_count == kOneMillion + 1);
        verify_tree(tree);
    }
}

}  // namespace

int main() {
    run_functional_suite_for_mode(opallock::LockMode::PessimisticRW);
    run_functional_suite_for_mode(opallock::LockMode::OptimisticVersion);
    run_functional_suite_for_mode(opallock::LockMode::McsExclusive);
    run_functional_suite_for_mode(opallock::LockMode::OpalHybrid);
    run_functional_suite_for_mode(opallock::LockMode::AdaptiveExtension);
    test_large_one_million_key_bulk_load();

    if (g_failures == 0) {
        std::cout << "[PASS] All OpalLock-Bench B+ Tree tests passed.\n";
        return 0;
    }

    std::cerr << "[FAIL] " << g_failures << " B+ Tree test assertion(s) failed.\n";
    return 1;
}
