#include "benchmarks/correctness_validator.hpp"

#include <algorithm>
#include <map>
#include <random>
#include <vector>

namespace opallock::benchmarks {

ValidationReport validate_against_sequential_reference(
    LockMode mode,
    std::uint64_t seed,
    std::size_t operations
) {
    constexpr std::size_t kInitialKeys = 200;
    const KeyDomainLayout domain{.dataset_size = kInitialKeys, .key_stride = 16};

    PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
        .partition_count = 4,
        .leaf_capacity = 6,
        .internal_capacity = 6,
        .expected_initial_keys = kInitialKeys,
        .lock_mode = mode,
        .key_space_size = domain.key_space_size(),
        .optimistic_max_retries = 8,
        .measure_lock_wait_time = false,
    });

    std::map<Key, Value> ref;
    std::vector<KeyValue> init_entries;
    init_entries.reserve(kInitialKeys);
    for (std::size_t i = 0; i < kInitialKeys; ++i) {
        const Key k = domain.key_for_index(i);
        const Value v = encode_benchmark_value(k, 1U);
        init_entries.push_back(KeyValue{.key = k, .value = v});
        ref.emplace(k, v);
    }

    if (tree.bulk_load(init_entries) != IndexStatus::Ok) {
        return ValidationReport{.ok = false, .verified_operations = 0, .message = "bulk_load failed"};
    }

    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<std::size_t> op_dist(0, 99);
    std::uniform_int_distribution<std::size_t> idx_dist(0, kInitialKeys - 1);
    std::uniform_int_distribution<std::size_t> scan_dist(1, 25);

    std::uint64_t insert_seq = 0;
    std::uint32_t epoch = 2;
    std::vector<KeyValue> scan_out;

    for (std::size_t op = 0; op < operations; ++op) {
        const std::size_t roll = op_dist(rng);
        if (roll < 35) {
            const Key k = (op % 5 == 0) ? domain.insert_key_for_seq(insert_seq + 100) : domain.key_for_index(idx_dist(rng));
            Value actual = 0;
            const IndexStatus st = tree.get(k, actual);
            const auto it = ref.find(k);
            if (it == ref.end()) {
                if (st != IndexStatus::NotFound || actual != 0) {
                    return ValidationReport{.ok = false, .verified_operations = op, .message = "GET mismatch on missing key"};
                }
            } else {
                if (st != IndexStatus::Ok || actual != it->second) {
                    return ValidationReport{.ok = false, .verified_operations = op, .message = "GET mismatch on present key"};
                }
            }
        } else if (roll < 65) {
            const Key k = (op % 7 == 0) ? domain.insert_key_for_seq(insert_seq + 200) : domain.key_for_index(idx_dist(rng));
            const Value nv = encode_benchmark_value(k, epoch++);
            const IndexStatus st = tree.update(k, nv);
            auto it = ref.find(k);
            if (it == ref.end()) {
                if (st != IndexStatus::NotFound) {
                    return ValidationReport{.ok = false, .verified_operations = op, .message = "UPDATE mismatch on missing key"};
                }
            } else {
                if (st != IndexStatus::Ok) {
                    return ValidationReport{.ok = false, .verified_operations = op, .message = "UPDATE mismatch on present key"};
                }
                it->second = nv;
            }
        } else if (roll < 85) {
            const bool dup = (op % 4 == 0);
            const Key k = dup ? domain.key_for_index(idx_dist(rng)) : domain.insert_key_for_seq(insert_seq++);
            const Value v = encode_benchmark_value(k, 1U);
            const IndexStatus st = tree.insert(k, v);
            const auto [_, inserted] = ref.emplace(k, v);
            const IndexStatus expected = inserted ? IndexStatus::Ok : IndexStatus::AlreadyExists;
            if (st != expected) {
                return ValidationReport{.ok = false, .verified_operations = op, .message = "INSERT status mismatch vs std::map"};
            }
        } else {
            const Key start_k = domain.key_for_index(idx_dist(rng));
            const std::size_t len = scan_dist(rng);
            if (tree.range_scan(start_k, len, scan_out) != IndexStatus::Ok) {
                return ValidationReport{.ok = false, .verified_operations = op, .message = "RANGE_SCAN failed"};
            }
            std::vector<KeyValue> expected;
            for (auto it = ref.lower_bound(start_k); it != ref.end() && expected.size() < len; ++it) {
                expected.push_back(KeyValue{.key = it->first, .value = it->second});
            }
            if (scan_out.size() != expected.size()) {
                return ValidationReport{.ok = false, .verified_operations = op, .message = "RANGE_SCAN length mismatch"};
            }
            for (std::size_t i = 0; i < expected.size(); ++i) {
                if (scan_out[i].key != expected[i].key || scan_out[i].value != expected[i].value) {
                    return ValidationReport{.ok = false, .verified_operations = op, .message = "RANGE_SCAN entry mismatch"};
                }
            }
        }
    }

    std::string inv_err;
    if (!tree.verify_invariants(&inv_err)) {
        return ValidationReport{.ok = false, .verified_operations = operations, .message = "Invariant check failed: " + inv_err};
    }
    if (tree.stats().key_count != ref.size()) {
        return ValidationReport{.ok = false, .verified_operations = operations, .message = "Final key_count mismatch vs std::map"};
    }

    return ValidationReport{
        .ok = true,
        .verified_operations = operations,
        .message = "Sequential reference equivalence passed",
    };
}

ValidationReport validate_pre_run(
    const PartitionedBPlusTree& tree,
    KeyDomainLayout domain,
    std::size_t expected_keys
) {
    if (tree.stats().key_count != expected_keys) {
        return ValidationReport{.ok = false, .verified_operations = 0, .message = "Initial key_count mismatch"};
    }
    std::string inv_err;
    if (!tree.verify_invariants(&inv_err)) {
        return ValidationReport{.ok = false, .verified_operations = 0, .message = "Pre-run invariant failure: " + inv_err};
    }

    // Deterministic sample lookups across the dataset.
    const std::size_t step = std::max<std::size_t>(1, expected_keys / 32);
    std::size_t checked = 0;
    for (std::size_t idx = 0; idx < expected_keys; idx += step) {
        const Key k = domain.key_for_index(idx);
        Value val = 0;
        if (tree.get(k, val) != IndexStatus::Ok || val != encode_benchmark_value(k, 1U)) {
            return ValidationReport{.ok = false, .verified_operations = checked, .message = "Initial key lookup mismatch"};
        }
        ++checked;
    }

    return ValidationReport{
        .ok = true,
        .verified_operations = checked,
        .message = "Pre-run dataset consistency verified",
    };
}

ValidationReport validate_post_run(
    const PartitionedBPlusTree& tree,
    std::size_t expected_keys,
    std::uint64_t worker_errors
) {
    if (worker_errors > 0) {
        return ValidationReport{
            .ok = false,
            .verified_operations = 0,
            .message = "Worker threads reported " + std::to_string(worker_errors) + " operation error(s)",
        };
    }
    if (tree.stats().key_count != expected_keys) {
        return ValidationReport{
            .ok = false,
            .verified_operations = 0,
            .message = "Post-run key_count mismatch (expected " + std::to_string(expected_keys) +
                       ", got " + std::to_string(tree.stats().key_count) + ")",
        };
    }
    std::string inv_err;
    if (!tree.verify_invariants(&inv_err)) {
        return ValidationReport{
            .ok = false,
            .verified_operations = 0,
            .message = "Post-run invariant failure: " + inv_err,
        };
    }
    return ValidationReport{
        .ok = true,
        .verified_operations = expected_keys,
        .message = "Post-run integrity and B+ Tree invariants verified",
    };
}

}  // namespace opallock::benchmarks
