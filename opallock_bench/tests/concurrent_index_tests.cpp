#include "common/types.hpp"
#include "index/bplus_tree.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, std::string_view expr, int line) {
    if (!condition) {
        ++g_failures;
        std::cerr << "[FAIL] concurrent_index_tests line " << line << ": " << expr << '\n';
    }
}

#define CONC_CHECK(cond) check_impl(static_cast<bool>(cond), #cond, __LINE__)

[[nodiscard]] constexpr opallock::Value encode_value(opallock::Key key, std::uint32_t tag) noexcept {
    return (key << 32) | static_cast<opallock::Value>(tag);
}

[[nodiscard]] constexpr bool value_matches_key(opallock::Key key, opallock::Value value) noexcept {
    return (value >> 32) == (key & 0xFFFFFFFFULL);
}

void run_mixed_workload_stress(opallock::LockMode mode) {
    using namespace opallock;

    constexpr std::size_t kInitialKeys = 8'000;
    constexpr std::size_t kThreads = 4;
    constexpr std::size_t kInsertsPerThread = 1'000;
    constexpr std::size_t kOpsPerThread = 6'000;
    constexpr std::size_t kKeySpace = 16'000;

    PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
        .partition_count = 8,
        .leaf_capacity = 8,
        .internal_capacity = 8,
        .expected_initial_keys = kInitialKeys,
        .lock_mode = mode,
        .key_space_size = kKeySpace,
        .optimistic_max_retries = 8,
        .measure_lock_wait_time = true,
    });

    std::vector<KeyValue> initial;
    initial.reserve(kInitialKeys);
    for (std::size_t i = 0; i < kInitialKeys; ++i) {
        // Even keys [0, 16000) leave odd keys available for disjoint concurrent inserts.
        const Key k = static_cast<Key>(i * 2);
        initial.push_back(KeyValue{.key = k, .value = encode_value(k, 1)});
    }
    CONC_CHECK(tree.bulk_load(initial) == IndexStatus::Ok);

    std::atomic<std::uint64_t> torn_values{0};
    std::atomic<std::uint64_t> invalid_scan_order{0};
    std::atomic<std::uint64_t> failed_inserts{0};
    std::atomic<std::uint64_t> ready_count{0};
    std::atomic<bool> go{false};

    std::vector<std::thread> workers;
    workers.reserve(kThreads);

    for (std::size_t tid = 0; tid < kThreads; ++tid) {
        workers.emplace_back([&, tid] {
            std::mt19937_64 rng(20260401ULL + tid * 977ULL);
            std::uniform_int_distribution<std::size_t> op_dist(0, 99);
            std::uniform_int_distribution<std::size_t> init_idx_dist(0, kInitialKeys - 1);
            std::uniform_int_distribution<std::size_t> scan_len_dist(10, 50);

            std::size_t inserted_so_far = 0;
            std::uint32_t update_epoch = 2;

            ready_count.fetch_add(1, std::memory_order_acq_rel);
            while (!go.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }

            std::vector<KeyValue> scan_buf;
            for (std::size_t op = 0; op < kOpsPerThread; ++op) {
                const std::size_t roll = op_dist(rng);

                if (roll < 40) {
                    // GET on existing key
                    const Key k = static_cast<Key>(init_idx_dist(rng) * 2);
                    Value v = 0;
                    const IndexStatus st = tree.get(k, v);
                    if (st != IndexStatus::Ok || !value_matches_key(k, v)) {
                        torn_values.fetch_add(1, std::memory_order_relaxed);
                    }
                } else if (roll < 65) {
                    // UPDATE existing key while preserving key tag in upper 32 bits
                    const Key k = static_cast<Key>(init_idx_dist(rng) * 2);
                    const IndexStatus st = tree.update(k, encode_value(k, update_epoch++));
                    if (st != IndexStatus::Ok) {
                        torn_values.fetch_add(1, std::memory_order_relaxed);
                    }
                } else if (roll < 85 && inserted_so_far < kInsertsPerThread) {
                    // INSERT disjoint odd key owned uniquely by this thread
                    const Key k = static_cast<Key>((inserted_so_far * kThreads + tid) * 2 + 1);
                    const IndexStatus st = tree.insert(k, encode_value(k, 1));
                    if (st != IndexStatus::Ok) {
                        failed_inserts.fetch_add(1, std::memory_order_relaxed);
                    }
                    ++inserted_so_far;
                } else {
                    // RANGE_SCAN across leaf and partition boundaries
                    const Key start_k = static_cast<Key>(init_idx_dist(rng) * 2);
                    const std::size_t len = scan_len_dist(rng);
                    const IndexStatus st = tree.range_scan(start_k, len, scan_buf);
                    if (st != IndexStatus::Ok || scan_buf.size() > len) {
                        invalid_scan_order.fetch_add(1, std::memory_order_relaxed);
                        continue;
                    }
                    for (std::size_t i = 0; i < scan_buf.size(); ++i) {
                        if (scan_buf[i].key < start_k || !value_matches_key(scan_buf[i].key, scan_buf[i].value)) {
                            torn_values.fetch_add(1, std::memory_order_relaxed);
                        }
                        if (i > 0 && scan_buf[i].key <= scan_buf[i - 1].key) {
                            invalid_scan_order.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
            }

            // Finish inserting any remaining keys from this thread's disjoint set.
            while (inserted_so_far < kInsertsPerThread) {
                const Key k = static_cast<Key>((inserted_so_far * kThreads + tid) * 2 + 1);
                if (tree.insert(k, encode_value(k, 1)) != IndexStatus::Ok) {
                    failed_inserts.fetch_add(1, std::memory_order_relaxed);
                }
                ++inserted_so_far;
            }
        });
    }

    while (ready_count.load(std::memory_order_acquire) < kThreads) {
        std::this_thread::yield();
    }
    go.store(true, std::memory_order_release);

    for (auto& w : workers) {
        w.join();
    }

    if (torn_values.load() > 0 || invalid_scan_order.load() > 0 || failed_inserts.load() > 0) {
        std::cerr << "[DIAG] mode=" << to_string(mode)
                  << " torn=" << torn_values.load()
                  << " scan_err=" << invalid_scan_order.load()
                  << " ins_err=" << failed_inserts.load() << '\n';
    }
    CONC_CHECK(torn_values.load() == 0);
    CONC_CHECK(invalid_scan_order.load() == 0);
    CONC_CHECK(failed_inserts.load() == 0);

    std::string inv_err;
    CONC_CHECK(tree.verify_invariants(&inv_err));
    if (!inv_err.empty()) {
        std::cerr << "Invariant error (" << to_string(mode) << "): " << inv_err << '\n';
    }

    const std::size_t expected_total = kInitialKeys + kThreads * kInsertsPerThread;
    CONC_CHECK(tree.stats().key_count == expected_total);

    // Verify zero lost inserts across every thread's disjoint key range.
    for (std::size_t tid = 0; tid < kThreads; ++tid) {
        for (std::size_t idx = 0; idx < kInsertsPerThread; ++idx) {
            const Key k = static_cast<Key>((idx * kThreads + tid) * 2 + 1);
            Value v = 0;
            const IndexStatus st = tree.get(k, v);
            if (st != IndexStatus::Ok || !value_matches_key(k, v)) {
                std::vector<KeyValue> ctx_scan;
                (void)tree.range_scan(k >= 4 ? k - 4 : 0, 10, ctx_scan);
                std::cerr << "[DIAG] mode=" << to_string(mode)
                          << " missing/mismatch k=" << k
                          << " status=" << static_cast<int>(st)
                          << " v_hi=" << (v >> 32)
                          << " v_lo=" << (v & 0xFFFFFFFFULL)
                          << " neighbors:";
                for (const auto& kv : ctx_scan) {
                    std::cerr << " (" << kv.key << ":" << (kv.value >> 32) << "," << (kv.value & 0xFFFFFFFFULL) << ")";
                }
                std::cerr << '\n';
            }
            CONC_CHECK(st == IndexStatus::Ok && value_matches_key(k, v));
        }
    }

    const auto metrics = tree.collect_metrics();
    CONC_CHECK(metrics.read_operations > 0);
    CONC_CHECK(metrics.write_operations > 0);
    if (mode == LockMode::PessimisticRW) {
        CONC_CHECK(metrics.rw_shared_acquisitions > 0);
        CONC_CHECK(metrics.rw_exclusive_acquisitions > 0);
    } else if (mode == LockMode::OptimisticVersion) {
        CONC_CHECK(metrics.optimistic_attempts > 0);
        CONC_CHECK(metrics.optimistic_validations_succeeded > 0 || metrics.optimistic_fallbacks > 0);
    } else if (mode == LockMode::McsExclusive) {
        CONC_CHECK(metrics.mcs_acquisitions > 0);
    } else if (mode == LockMode::OpalHybrid || mode == LockMode::AdaptiveExtension) {
        CONC_CHECK(metrics.optimistic_attempts > 0);
        CONC_CHECK(metrics.updates_submitted > 0);
        CONC_CHECK(metrics.updates_processed > 0);
        CONC_CHECK(metrics.batches_formed > 0);
        CONC_CHECK(metrics.mcs_acquisitions > 0);
    }
}

void test_optimistic_hot_contention_retry_and_fallback() {
    using namespace opallock;

    PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
        .partition_count = 1,
        .leaf_capacity = 8,
        .internal_capacity = 8,
        .expected_initial_keys = 32,
        .lock_mode = LockMode::OptimisticVersion,
        .key_space_size = 64,
        .optimistic_max_retries = 2,
        .measure_lock_wait_time = true,
    });

    std::vector<KeyValue> init;
    for (Key k = 0; k < 32; ++k) {
        init.push_back(KeyValue{.key = k, .value = encode_value(k, 1)});
    }
    CONC_CHECK(tree.bulk_load(init) == IndexStatus::Ok);

    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> bad_reads{0};

    std::vector<std::thread> writers;
    for (int w = 0; w < 3; ++w) {
        writers.emplace_back([&, w] {
            std::uint32_t epoch = 2;
            for (int iter = 0; iter < 5'000; ++iter) {
                const Key k = static_cast<Key>((iter + w) % 32);
                (void)tree.update(k, encode_value(k, epoch++));
            }
        });
    }

    std::vector<std::thread> readers;
    for (int r = 0; r < 3; ++r) {
        readers.emplace_back([&, r] {
            std::vector<KeyValue> scan;
            std::size_t iter = 0;
            while (!stop.load(std::memory_order_acquire) || iter < 100) {
                const Key k = static_cast<Key>((iter + static_cast<std::size_t>(r)) % 32);
                Value v = 0;
                if (tree.get(k, v) != IndexStatus::Ok || !value_matches_key(k, v)) {
                    bad_reads.fetch_add(1, std::memory_order_relaxed);
                }
                if ((iter & 7U) == 0U) {
                    (void)tree.range_scan(k, 12, scan);
                    for (const auto& kv : scan) {
                        if (!value_matches_key(kv.key, kv.value)) {
                            bad_reads.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
                ++iter;
            }
        });
    }

    for (auto& w : writers) {
        w.join();
    }
    stop.store(true, std::memory_order_release);
    for (auto& r : readers) {
        r.join();
    }

    CONC_CHECK(bad_reads.load() == 0);
    std::string err;
    CONC_CHECK(tree.verify_invariants(&err));
    const auto metrics = tree.collect_metrics();
    CONC_CHECK(metrics.optimistic_attempts > 0);
    CONC_CHECK(metrics.lock_wait_samples >= metrics.optimistic_fallbacks);
}

}  // namespace

int main() {
    run_mixed_workload_stress(opallock::LockMode::PessimisticRW);
    run_mixed_workload_stress(opallock::LockMode::OptimisticVersion);
    run_mixed_workload_stress(opallock::LockMode::McsExclusive);
    run_mixed_workload_stress(opallock::LockMode::OpalHybrid);
    run_mixed_workload_stress(opallock::LockMode::AdaptiveExtension);
    test_optimistic_hot_contention_retry_and_fallback();

    if (g_failures == 0) {
        std::cout << "[PASS] All OpalLock-Bench concurrent mixed-operation index tests passed.\n";
        return 0;
    }

    std::cerr << "[FAIL] " << g_failures << " concurrent index test assertion(s) failed.\n";
    return 1;
}
