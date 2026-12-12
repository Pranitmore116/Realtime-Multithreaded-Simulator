#include "common/types.hpp"
#include "index/bplus_tree.hpp"
#include "locks/adaptive_controller.hpp"
#include "locks/opal_hybrid_lock.hpp"
#include "locks/update_batcher.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, std::string_view expr, int line) {
    if (!condition) {
        ++g_failures;
        std::cerr << "[FAIL] hybrid_sync_tests line " << line << ": " << expr << '\n';
    }
}

#define HYBRID_CHECK(cond) check_impl(static_cast<bool>(cond), #cond, __LINE__)

// ============================================================================
// 1. Optimistic Read Tests (OpalHybridLock)
// ============================================================================
void test_opal_optimistic_read_paths() {
    using namespace opallock;

    OpalHybridLock lock(BatcherConfig{.capacity = 16, .max_batch_size = 8});

    // Stable read validation
    const auto tok0 = lock.try_begin_read();
    HYBRID_CHECK(tok0.has_value());
    HYBRID_CHECK(tok0->version == 0);
    HYBRID_CHECK(lock.validate_read(*tok0));

    // Concurrent NonSmoWriteGuard invalidates optimistic read
    {
        OpalHybridLock::NonSmoWriteGuard wg(lock);
        HYBRID_CHECK(!lock.try_begin_read().has_value());
        HYBRID_CHECK(!lock.validate_read(*tok0));
    }
    HYBRID_CHECK(!lock.validate_read(*tok0));

    const auto tok2 = lock.try_begin_read();
    HYBRID_CHECK(tok2.has_value() && tok2->version == 2 && lock.validate_read(*tok2));

    // Concurrent batch flush advances version by +2 and invalidates tok2
    int dummy = 0;
    auto fn = [](void*, void* ctx) noexcept { ++(*static_cast<int*>(ctx)); };
    HYBRID_CHECK(lock.submit_update_and_wait(UpdateBatchTask{.apply_fn = fn, .context = &dummy}, 8));
    HYBRID_CHECK(dummy == 1);
    HYBRID_CHECK(!lock.validate_read(*tok2));

    // Missing-key & fallback correctness on PartitionedBPlusTree(OpalHybrid)
    PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
        .partition_count = 4,
        .leaf_capacity = 8,
        .internal_capacity = 8,
        .expected_initial_keys = 64,
        .lock_mode = LockMode::OpalHybrid,
        .key_space_size = 64,
        .optimistic_max_retries = 3,
        .measure_lock_wait_time = true,
    });
    HYBRID_CHECK(tree.insert(10, 100) == IndexStatus::Ok);
    Value v = 999;
    HYBRID_CHECK(tree.get(11, v) == IndexStatus::NotFound && v == 0);
    HYBRID_CHECK(tree.get(10, v) == IndexStatus::Ok && v == 100);
}

// ============================================================================
// 2. Function-Pointer Update Batching Tests
// ============================================================================
void test_update_batching_unit_and_saturation() {
    using namespace opallock;

    struct SharedArrayState {
        std::atomic<std::uint64_t> a{0};
        std::atomic<std::uint64_t> b{0};
        std::vector<std::uint64_t> order_log;
    } state;

    struct TaskCtx {
        std::uint64_t seq{0};
    };

    auto apply_pair_and_log = [](void* payload, void* ctx_ptr) noexcept {
        auto* st = static_cast<SharedArrayState*>(payload);
        auto* ctx = static_cast<TaskCtx*>(ctx_ptr);
        const std::uint64_t next_a = st->a.load(std::memory_order_relaxed) + 1;
        st->a.store(next_a, std::memory_order_release);
        st->b.store(next_a, std::memory_order_release);
        if (ctx != nullptr) {
            st->order_log.push_back(ctx->seq);
        }
    };

    // Single, multiple, partial, full, and saturated queue tests
    {
        OpalHybridLock lock(BatcherConfig{.capacity = 4, .max_batch_size = 4}, &state);

        // Single update
        TaskCtx c1{1};
        HYBRID_CHECK(lock.try_submit_update(UpdateBatchTask{.apply_fn = apply_pair_and_log, .context = &c1}));
        HYBRID_CHECK(lock.flush_pending_updates(2) == 1);
        HYBRID_CHECK(state.a.load() == 1 && state.b.load() == 1);

        // Full queue + saturation rejection
        std::array<TaskCtx, 4> ctxs{{{10}, {20}, {30}, {40}}};
        for (auto& c : ctxs) {
            HYBRID_CHECK(lock.try_submit_update(UpdateBatchTask{.apply_fn = apply_pair_and_log, .context = &c}));
        }
        HYBRID_CHECK(lock.queue_depth() == 4);
        TaskCtx overflow{99};
        HYBRID_CHECK(!lock.try_submit_update(UpdateBatchTask{.apply_fn = apply_pair_and_log, .context = &overflow}));

        // Partial batch drain (limit=2) preserves strict FIFO order [10, 20], leaving [30, 40]
        HYBRID_CHECK(lock.flush_pending_updates(2) == 2);
        HYBRID_CHECK(lock.flush_pending_updates(4) == 2);
        HYBRID_CHECK(lock.queue_depth() == 0);
        const std::vector<std::uint64_t> expected_order{1, 10, 20, 30, 40};
        HYBRID_CHECK(state.order_log == expected_order);

        // Invalid null function pointer rejected
        HYBRID_CHECK(!lock.try_submit_update(UpdateBatchTask{.apply_fn = nullptr}));

        // Shutdown prevents subsequent submissions
        lock.shutdown();
        HYBRID_CHECK(lock.is_shutdown());
        HYBRID_CHECK(!lock.try_submit_update(UpdateBatchTask{.apply_fn = apply_pair_and_log, .context = &c1}));
        HYBRID_CHECK(!lock.submit_update_and_wait(UpdateBatchTask{.apply_fn = apply_pair_and_log, .context = &c1}, 4));
    }

    // Concurrent submissions + no partially visible batch updates to optimistic readers
    {
        struct BatchPair {
            std::atomic<std::uint64_t> x{0};
            std::atomic<std::uint64_t> y{0};
        } pair;

        auto inc_both = [](void* payload, void*) noexcept {
            auto* p = static_cast<BatchPair*>(payload);
            const std::uint64_t nx = p->x.load(std::memory_order_relaxed) + 1;
            p->x.store(nx, std::memory_order_release);
            // Deliberately separate stores; optimistic readers must never observe x != y!
            p->y.store(nx, std::memory_order_release);
        };

        OpalHybridLock lock(BatcherConfig{.capacity = 16, .max_batch_size = 8}, &pair);
        constexpr int kUpdaters = 4;
        constexpr int kUpdatesPerThread = 3'000;
        std::atomic<bool> stop_readers{false};
        std::atomic<std::uint64_t> torn_reads{0};

        std::vector<std::thread> updaters;
        for (int u = 0; u < kUpdaters; ++u) {
            updaters.emplace_back([&] {
                for (int i = 0; i < kUpdatesPerThread; ++i) {
                    const UpdateBatchTask t{.apply_fn = inc_both, .context = nullptr};
                    if (!lock.submit_update_and_wait(t, 8)) {
                        torn_reads.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            });
        }

        std::vector<std::thread> readers;
        for (int r = 0; r < 3; ++r) {
            readers.emplace_back([&] {
                std::uint64_t min_reads = 0;
                while (!stop_readers.load(std::memory_order_acquire) || min_reads < 100) {
                    ++min_reads;
                    const auto tok = lock.try_begin_read();
                    if (!tok.has_value()) {
                        cpu_relax();
                        continue;
                    }
                    const std::uint64_t vx = pair.x.load(std::memory_order_acquire);
                    const std::uint64_t vy = pair.y.load(std::memory_order_acquire);
                    if (!lock.validate_read(*tok)) {
                        continue;
                    }
                    if (vx != vy) {
                        torn_reads.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            });
        }

        for (auto& t : updaters) {
            t.join();
        }
        stop_readers.store(true, std::memory_order_release);
        for (auto& t : readers) {
            t.join();
        }

        HYBRID_CHECK(torn_reads.load() == 0);
        HYBRID_CHECK(pair.x.load() == static_cast<std::uint64_t>(kUpdaters * kUpdatesPerThread));
        HYBRID_CHECK(pair.y.load() == static_cast<std::uint64_t>(kUpdaters * kUpdatesPerThread));
    }
}

// ============================================================================
// 3. MCS Structural Modification Tests (Non-SMO vs SMO Escalation & Splits)
// ============================================================================
void test_mcs_smo_coordination_and_non_smo_fast_path() {
    using namespace opallock;

    // 1. Non-splitting inserts must NOT acquire MCS structural lock;
    //    overflowing inserts MUST escalate to MCS and record leaf/internal/root splits.
    PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
        .partition_count = 1,
        .leaf_capacity = 4,
        .internal_capacity = 4,
        .expected_initial_keys = 128,
        .lock_mode = LockMode::OpalHybrid,
        .key_space_size = 128,
        .optimistic_max_retries = 8,
        .measure_lock_wait_time = true,
    });

    // First 4 inserts fit in root leaf -> zero MCS acquisitions, zero splits.
    for (Key k = 1; k <= 4; ++k) {
        HYBRID_CHECK(tree.insert(k, k * 10) == IndexStatus::Ok);
    }
    auto m1 = tree.collect_metrics();
    HYBRID_CHECK(m1.mcs_acquisitions == 0);
    HYBRID_CHECK(m1.leaf_splits == 0);

    // Next 60 inserts force repeated leaf, internal, and root splits via MCS SmoGuard.
    for (Key k = 5; k <= 64; ++k) {
        HYBRID_CHECK(tree.insert(k, k * 10) == IndexStatus::Ok);
    }
    auto m2 = tree.collect_metrics();
    HYBRID_CHECK(m2.mcs_acquisitions > 0);
    HYBRID_CHECK(m2.leaf_splits > 0);
    HYBRID_CHECK(m2.internal_splits > 0);
    HYBRID_CHECK(m2.root_splits >= 2);
    HYBRID_CHECK(tree.stats().tree_height >= 3);

    std::string err;
    HYBRID_CHECK(tree.verify_invariants(&err));

    // 2. Concurrent SmoGuard stress test on OpalHybridLock directly.
    OpalHybridLock hybrid;
    constexpr int kThreads = 6;
    constexpr int kSmoIters = 4'000;
    std::uint64_t shared_struct_a = 0;
    std::uint64_t shared_struct_b = 0;
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&] {
            McsQNode qnode;
            for (int i = 0; i < kSmoIters; ++i) {
                OpalHybridLock::SmoGuard guard(hybrid, qnode);
                ++shared_struct_a;
                ++shared_struct_b;
            }
        });
    }
    for (auto& t : threads) {
        t.join();
    }
    HYBRID_CHECK(shared_struct_a == static_cast<std::uint64_t>(kThreads * kSmoIters));
    HYBRID_CHECK(shared_struct_b == static_cast<std::uint64_t>(kThreads * kSmoIters));
}

// ============================================================================
// 4. Bounded History-Based Linearizability Verifier + Hybrid Integration
// ============================================================================
void test_bounded_history_linearizability() {
    using namespace opallock;

    struct HistoryOp {
        std::uint64_t invoke_tick{0};
        std::uint64_t return_tick{0};
        OpType op{OpType::Get};
        Key key{0};
        Value arg_val{0};
        IndexStatus status{IndexStatus::Ok};
        Value ret_val{0};
    };

    struct StateKey {
        std::uint32_t used_mask{0};
        std::array<std::uint8_t, 4> present{};
        std::array<Value, 4> vals{};

        bool operator==(const StateKey&) const noexcept = default;
    };

    struct StateHash {
        std::size_t operator()(const StateKey& s) const noexcept {
            std::size_t h = s.used_mask;
            for (std::size_t i = 0; i < 4; ++i) {
                h ^= (static_cast<std::size_t>(s.present[i]) + 0x9e3779b9U + (h << 6) + (h >> 2));
                h ^= (static_cast<std::size_t>(s.vals[i]) + 0x9e3779b9U + (h << 6) + (h >> 2));
            }
            return h;
        }
    };

    for (std::uint64_t seed = 1; seed <= 6; ++seed) {
        PartitionedBPlusTree tree(PartitionedBPlusTreeConfig{
            .partition_count = 2,
            .leaf_capacity = 4,
            .internal_capacity = 4,
            .expected_initial_keys = 8,
            .lock_mode = LockMode::OpalHybrid,
            .key_space_size = 4,
            .optimistic_max_retries = 4,
            .measure_lock_wait_time = false,
            .opal_batch_capacity = 16,
            .opal_max_batch_size = 8,
        });

        const KeyValue init[] = {{0, 1000}, {1, 1001}};
        HYBRID_CHECK(tree.bulk_load(init) == IndexStatus::Ok);

        constexpr std::size_t kThreads = 3;
        constexpr std::size_t kOpsPerThread = 7;  // 21 total ops -> exact bitmask <= 2^21
        std::atomic<std::uint64_t> g_tick{1};
        std::atomic<std::size_t> ready{0};
        std::atomic<bool> go{false};

        std::array<std::vector<HistoryOp>, kThreads> thread_logs;
        std::vector<std::thread> workers;

        for (std::size_t tid = 0; tid < kThreads; ++tid) {
            thread_logs[tid].reserve(kOpsPerThread);
            workers.emplace_back([&, tid] {
                std::mt19937_64 rng(seed * 1000ULL + tid * 37ULL);
                std::uniform_int_distribution<int> op_roll(0, 9);
                std::uniform_int_distribution<Key> key_dist(0, 3);
                std::uint32_t seq = 1;

                ready.fetch_add(1, std::memory_order_acq_rel);
                while (!go.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }

                for (std::size_t i = 0; i < kOpsPerThread; ++i) {
                    const int roll = op_roll(rng);
                    const Key k = key_dist(rng);
                    HistoryOp rec{};
                    if (roll < 4) {
                        rec.op = OpType::Get;
                        rec.key = k;
                        rec.invoke_tick = g_tick.fetch_add(1, std::memory_order_acq_rel);
                        rec.status = tree.get(k, rec.ret_val);
                        rec.return_tick = g_tick.fetch_add(1, std::memory_order_acq_rel);
                    } else if (roll < 7) {
                        rec.op = OpType::Update;
                        rec.key = k;
                        rec.arg_val = ((static_cast<Value>(tid + 1) << 24) | seq++);
                        rec.invoke_tick = g_tick.fetch_add(1, std::memory_order_acq_rel);
                        rec.status = tree.update(k, rec.arg_val);
                        rec.return_tick = g_tick.fetch_add(1, std::memory_order_acq_rel);
                    } else {
                        rec.op = OpType::Insert;
                        rec.key = k;
                        rec.arg_val = ((static_cast<Value>(tid + 1) << 24) | seq++);
                        rec.invoke_tick = g_tick.fetch_add(1, std::memory_order_acq_rel);
                        rec.status = tree.insert(k, rec.arg_val);
                        rec.return_tick = g_tick.fetch_add(1, std::memory_order_acq_rel);
                    }
                    thread_logs[tid].push_back(rec);
                }
            });
        }

        while (ready.load(std::memory_order_acquire) < kThreads) {
            std::this_thread::yield();
        }
        go.store(true, std::memory_order_release);
        for (auto& w : workers) {
            w.join();
        }

        std::vector<HistoryOp> ops;
        for (const auto& log : thread_logs) {
            ops.insert(ops.end(), log.begin(), log.end());
        }

        StateKey initial_state{};
        initial_state.present = {1, 1, 0, 0};
        initial_state.vals = {1000, 1001, 0, 0};
        const std::uint32_t full_mask = (1U << static_cast<unsigned>(ops.size())) - 1U;
        std::unordered_set<StateKey, StateHash> dead_states;

        auto search = [&](auto& self, StateKey st) -> bool {
            if (st.used_mask == full_mask) {
                return true;
            }
            if (dead_states.contains(st)) {
                return false;
            }

            std::uint64_t min_ret = std::numeric_limits<std::uint64_t>::max();
            for (std::size_t i = 0; i < ops.size(); ++i) {
                if ((st.used_mask & (1U << static_cast<unsigned>(i))) == 0U) {
                    min_ret = std::min(min_ret, ops[i].return_tick);
                }
            }

            for (std::size_t i = 0; i < ops.size(); ++i) {
                if ((st.used_mask & (1U << static_cast<unsigned>(i))) != 0U) {
                    continue;
                }
                const auto& op = ops[i];
                if (op.invoke_tick > min_ret) {
                    continue;  // Another unfinished op strictly preceded `op`.
                }

                StateKey next = st;
                next.used_mask |= (1U << static_cast<unsigned>(i));
                bool matches = false;

                if (op.op == OpType::Get) {
                    if (st.present[op.key]) {
                        matches = (op.status == IndexStatus::Ok && op.ret_val == st.vals[op.key]);
                    } else {
                        matches = (op.status == IndexStatus::NotFound && op.ret_val == 0);
                    }
                } else if (op.op == OpType::Update) {
                    if (st.present[op.key]) {
                        matches = (op.status == IndexStatus::Ok);
                        next.vals[op.key] = op.arg_val;
                    } else {
                        matches = (op.status == IndexStatus::NotFound);
                    }
                } else if (op.op == OpType::Insert) {
                    if (st.present[op.key]) {
                        matches = (op.status == IndexStatus::AlreadyExists);
                    } else {
                        matches = (op.status == IndexStatus::Ok);
                        next.present[op.key] = 1;
                        next.vals[op.key] = op.arg_val;
                    }
                }

                if (matches && self(self, next)) {
                    return true;
                }
            }

            dead_states.insert(st);
            return false;
        };

        HYBRID_CHECK(search(search, initial_state));
    }
}

// ============================================================================
// 5. AdaptivePhaseController Tests (Hysteresis, Cooldown, Transitions)
// ============================================================================
void test_adaptive_phase_controller() {
    using namespace opallock;

    const auto t0 = std::chrono::steady_clock::time_point{};
    AdaptiveControllerConfig cfg{};
    cfg.enabled = true;
    cfg.cooldown_ms = 50;

    AdaptivePhaseController ctrl(cfg, t0);
    HYBRID_CHECK(ctrl.current_policy_fast().state == AdaptiveContentionState::LowContention);
    HYBRID_CHECK(ctrl.current_policy_fast().target_batch_size == cfg.low_batch_size);

    // 1. Low contention stays LOW (initializes EMA at abort=0.02, write=0.05)
    auto p = ctrl.evaluate(
        AdaptiveObservation{.optimistic_abort_rate = 0.02, .write_ratio = 0.05},
        t0 + std::chrono::milliseconds(10)
    );
    HYBRID_CHECK(p.state == AdaptiveContentionState::LowContention);

    // 2. Single transient moderate spike is damped by EMA (alpha=0.35),
    //    then sustained moderate workload triggers MODERATE after cooldown.
    p = ctrl.evaluate(
        AdaptiveObservation{.optimistic_abort_rate = 0.25, .write_ratio = 0.50},
        t0 + std::chrono::milliseconds(30)
    );
    HYBRID_CHECK(p.state == AdaptiveContentionState::LowContention);

    p = ctrl.evaluate(
        AdaptiveObservation{.optimistic_abort_rate = 0.25, .write_ratio = 0.50},
        t0 + std::chrono::milliseconds(60)
    );
    HYBRID_CHECK(p.state == AdaptiveContentionState::ModerateContention);
    HYBRID_CHECK(p.target_batch_size == cfg.moderate_batch_size);

    // 3. Cooldown prevents immediate jump to HIGH within 50ms window
    p = ctrl.evaluate(
        AdaptiveObservation{.optimistic_abort_rate = 0.90, .write_ratio = 0.98},
        t0 + std::chrono::milliseconds(80)
    );
    HYBRID_CHECK(p.state == AdaptiveContentionState::ModerateContention);
    HYBRID_CHECK(ctrl.metrics_snapshot().cooldown_activations == 1);

    // 4. After cooldown expires, transitions to HIGH with bounded backpressure & tight retries
    p = ctrl.evaluate(
        AdaptiveObservation{.optimistic_abort_rate = 0.70, .write_ratio = 0.90, .queue_utilization = 0.80},
        t0 + std::chrono::milliseconds(120)
    );
    HYBRID_CHECK(p.state == AdaptiveContentionState::HighContention);
    HYBRID_CHECK(p.target_batch_size == cfg.high_batch_size);
    HYBRID_CHECK(p.optimistic_max_retries == cfg.high_optimistic_max_retries);
    HYBRID_CHECK(p.backpressure_spins == cfg.high_backpressure_spins);

    // 5. Hysteresis band: smoothed abort_rate (~0.3516) sits between high_exit (0.25)
    //    and high_enter (0.40), holding HighContention instead of oscillating.
    p = ctrl.evaluate(
        AdaptiveObservation{.optimistic_abort_rate = 0.05, .write_ratio = 0.20},
        t0 + std::chrono::milliseconds(200)
    );
    HYBRID_CHECK(p.state == AdaptiveContentionState::HighContention);

    // 6. Sustained low contention eases EMA first to MODERATE (High -> Moderate)
    //    and then back to LOW (Moderate -> Low) once hysteresis exit & cooldown expire.
    for (int step = 0; step < 4; ++step) {
        p = ctrl.evaluate(
            AdaptiveObservation{.optimistic_abort_rate = 0.0, .write_ratio = 0.0},
            t0 + std::chrono::milliseconds(260 + step * 60)
        );
    }
    HYBRID_CHECK(p.state == AdaptiveContentionState::LowContention);

    const auto m = ctrl.metrics_snapshot(t0 + std::chrono::milliseconds(500));
    HYBRID_CHECK(m.state_transitions == 4);
    HYBRID_CHECK(m.cooldown_activations == 1);
    HYBRID_CHECK(m.time_in_low_ns > 0);
    HYBRID_CHECK(m.time_in_moderate_ns > 0);
    HYBRID_CHECK(m.time_in_high_ns > 0);

    // 7. Disabled controller stays fixed in LowContention and records 0 transitions
    AdaptiveControllerConfig disabled_cfg = cfg;
    disabled_cfg.enabled = false;
    AdaptivePhaseController disabled_ctrl(disabled_cfg, t0);
    const auto p_dis = disabled_ctrl.evaluate(
        AdaptiveObservation{.optimistic_abort_rate = 0.99, .write_ratio = 1.0},
        t0 + std::chrono::milliseconds(500)
    );
    HYBRID_CHECK(p_dis.state == AdaptiveContentionState::LowContention);
    HYBRID_CHECK(disabled_ctrl.metrics_snapshot().state_transitions == 0);
}

}  // namespace

int main() {
    test_opal_optimistic_read_paths();
    test_update_batching_unit_and_saturation();
    test_mcs_smo_coordination_and_non_smo_fast_path();
    test_bounded_history_linearizability();
    test_adaptive_phase_controller();

    if (g_failures == 0) {
        std::cout << "[PASS] All OpalLock-Bench Phase 3 hybrid synchronization tests passed.\n";
        return 0;
    }

    std::cerr << "[FAIL] " << g_failures << " hybrid synchronization test assertion(s) failed.\n";
    return 1;
}
