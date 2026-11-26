#include "locks/mcs_lock.hpp"
#include "locks/rw_lock.hpp"
#include "locks/versioned_lock.hpp"

#include <atomic>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <string_view>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, std::string_view expr, int line) {
    if (!condition) {
        ++g_failures;
        std::cerr << "[FAIL] sync_tests line " << line << ": " << expr << '\n';
    }
}

#define SYNC_CHECK(cond) check_impl(static_cast<bool>(cond), #cond, __LINE__)

void test_rw_lock_mutual_exclusion_and_shared_readers() {
    using namespace opallock;

    RwLock rw;

    // 1. Concurrent shared readers must be able to enter simultaneously.
    {
        constexpr int kReaders = 4;
        std::atomic<int> inside_readers{0};
        std::atomic<bool> saw_concurrent_readers{false};
        std::vector<std::thread> threads;

        for (int i = 0; i < kReaders; ++i) {
            threads.emplace_back([&] {
                RwLock::SharedGuard guard(rw);
                const int now = inside_readers.fetch_add(1, std::memory_order_acq_rel) + 1;
                if (now >= 2) {
                    saw_concurrent_readers.store(true, std::memory_order_release);
                }
                while (!saw_concurrent_readers.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                inside_readers.fetch_sub(1, std::memory_order_acq_rel);
            });
        }
        for (auto& t : threads) {
            t.join();
        }
        SYNC_CHECK(saw_concurrent_readers.load());
    }

    // 2. Exclusive mutual exclusion + reader/writer invariant consistency.
    {
        struct ProtectedPair {
            std::uint64_t a{0};
            std::uint64_t b{0};
        } shared_state;

        constexpr int kWriters = 4;
        constexpr int kReaders = 4;
        constexpr std::uint64_t kIters = 10'000;
        std::atomic<bool> done{false};
        std::atomic<std::uint64_t> torn_reads{0};

        std::vector<std::thread> writers;
        std::vector<std::thread> readers;

        for (int w = 0; w < kWriters; ++w) {
            writers.emplace_back([&] {
                for (std::uint64_t i = 0; i < kIters; ++i) {
                    RwLock::ExclusiveGuard guard(rw);
                    ++shared_state.a;
                    ++shared_state.b;
                }
            });
        }

        for (int r = 0; r < kReaders; ++r) {
            readers.emplace_back([&] {
                while (!done.load(std::memory_order_acquire)) {
                    RwLock::SharedGuard guard(rw);
                    if (shared_state.a != shared_state.b) {
                        torn_reads.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            });
        }

        for (auto& t : writers) {
            t.join();
        }
        done.store(true, std::memory_order_release);
        for (auto& t : readers) {
            t.join();
        }

        SYNC_CHECK(torn_reads.load() == 0);
        SYNC_CHECK(shared_state.a == kWriters * kIters);
        SYNC_CHECK(shared_state.b == kWriters * kIters);
    }

    // 3. Try-lock behavior.
    {
        RwLock::ExclusiveGuard eg(rw);
        RwLock::SharedGuard try_sg(rw, std::try_to_lock);
        SYNC_CHECK(!try_sg.owns_lock());
        eg.unlock();

        RwLock::SharedGuard try_sg2(rw, std::try_to_lock);
        SYNC_CHECK(try_sg2.owns_lock());
    }
}

void test_versioned_lock_protocol_and_stress() {
    using namespace opallock;

    VersionedLock vlock;

    // 1. Even version stable -> odd while writing -> even +2 after unlock.
    {
        const auto v0 = vlock.try_begin_read();
        SYNC_CHECK(v0.has_value());
        SYNC_CHECK(v0->version == 0);
        SYNC_CHECK(v0->is_quiescent());
        SYNC_CHECK(vlock.validate_read(*v0));

        {
            VersionedLock::WriteGuard wg(vlock);
            SYNC_CHECK(wg.owns_lock());
            // Odd version must reject optimistic start and invalidate prior token.
            SYNC_CHECK(!vlock.try_begin_read().has_value());
            SYNC_CHECK(!vlock.validate_read(*v0));
            SYNC_CHECK((vlock.current_version() & 1ULL) == 1ULL);
        }

        // Token sampled before write must remain invalid after write completes.
        SYNC_CHECK(!vlock.validate_read(*v0));
        const auto v2 = vlock.try_begin_read();
        SYNC_CHECK(v2.has_value());
        SYNC_CHECK(v2->version == 2);
        SYNC_CHECK(vlock.validate_read(*v2));
    }

    // 2. Multi-threaded optimistic validation + retry + fallback stress test.
    {
        struct AtomicPair {
            std::atomic<std::uint64_t> a{0};
            std::atomic<std::uint64_t> b{0};
        } pair;

        constexpr int kWriters = 3;
        constexpr int kReaders = 5;
        constexpr std::uint64_t kWriteIters = 15'000;
        constexpr std::uint32_t kMaxRetries = 4;

        std::atomic<bool> stop{false};
        std::atomic<std::uint64_t> torn_reads{0};
        std::atomic<std::uint64_t> opt_successes{0};
        std::atomic<std::uint64_t> opt_failures{0};
        std::atomic<std::uint64_t> fallbacks{0};

        std::vector<std::thread> writers;
        std::vector<std::thread> readers;

        for (int w = 0; w < kWriters; ++w) {
            writers.emplace_back([&] {
                for (std::uint64_t i = 0; i < kWriteIters; ++i) {
                    VersionedLock::WriteGuard wg(vlock);
                    const std::uint64_t next = pair.a.load(std::memory_order_relaxed) + 1;
                    pair.a.store(next, std::memory_order_release);
                    pair.b.store(next, std::memory_order_release);
                }
            });
        }

        for (int r = 0; r < kReaders; ++r) {
            readers.emplace_back([&] {
                std::uint64_t iterations = 0;
                while (!stop.load(std::memory_order_acquire) || iterations < 100) {
                    ++iterations;
                    bool resolved = false;
                    for (std::uint32_t attempt = 0; attempt <= kMaxRetries; ++attempt) {
                        const auto tok = vlock.try_begin_read();
                        if (!tok.has_value()) {
                            opt_failures.fetch_add(1, std::memory_order_relaxed);
                            cpu_relax();
                            continue;
                        }
                        const std::uint64_t va = pair.a.load(std::memory_order_acquire);
                        const std::uint64_t vb = pair.b.load(std::memory_order_acquire);
                        if (!vlock.validate_read(*tok)) {
                            opt_failures.fetch_add(1, std::memory_order_relaxed);
                            cpu_relax();
                            continue;
                        }
                        if (va != vb) {
                            torn_reads.fetch_add(1, std::memory_order_relaxed);
                        }
                        opt_successes.fetch_add(1, std::memory_order_relaxed);
                        resolved = true;
                        break;
                    }
                    if (!resolved) {
                        fallbacks.fetch_add(1, std::memory_order_relaxed);
                        VersionedLock::FallbackReadGuard fg(vlock);
                        const std::uint64_t va = pair.a.load(std::memory_order_acquire);
                        const std::uint64_t vb = pair.b.load(std::memory_order_acquire);
                        if (va != vb) {
                            torn_reads.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
            });
        }

        for (auto& t : writers) {
            t.join();
        }
        stop.store(true, std::memory_order_release);
        for (auto& t : readers) {
            t.join();
        }

        SYNC_CHECK(torn_reads.load() == 0);
        SYNC_CHECK(pair.a.load() == kWriters * kWriteIters);
        SYNC_CHECK(pair.b.load() == kWriters * kWriteIters);
        SYNC_CHECK(opt_successes.load() > 0 || fallbacks.load() > 0);
    }
}

void test_mcs_lock_handoff_and_stress() {
    using namespace opallock;

    McsLock mcs;

    // 1. Sequential repeated acquire/release on a caller-owned McsQNode.
    {
        McsQNode qnode;
        for (int i = 0; i < 10'000; ++i) {
            McsLock::McsGuard guard(mcs, qnode);
            SYNC_CHECK(guard.owns_lock());
        }
        SYNC_CHECK(!mcs.is_contended());
    }

    // 2. Explicit handoff and try_lock behavior.
    {
        McsQNode q1;
        McsQNode q2;
        McsLock::McsGuard g1(mcs, q1);
        SYNC_CHECK(mcs.is_contended());

        McsLock::McsGuard g2_try(mcs, q2, std::try_to_lock);
        SYNC_CHECK(!g2_try.owns_lock());

        std::atomic<bool> t2_queued{false};
        std::atomic<bool> t2_acquired{false};
        std::thread t2([&] {
            McsQNode q_worker;
            t2_queued.store(true, std::memory_order_release);
            McsLock::McsGuard gw(mcs, q_worker);
            t2_acquired.store(true, std::memory_order_release);
        });

        while (!t2_queued.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        std::this_thread::yield();
        g1.unlock();
        t2.join();
        SYNC_CHECK(t2_acquired.load());
        SYNC_CHECK(!mcs.is_contended());
    }

    // 3. High-contention multi-thread mutual exclusion stress test.
    {
        constexpr int kThreads = 8;
        constexpr std::uint64_t kIters = 25'000;
        std::uint64_t non_atomic_counter_a = 0;
        std::uint64_t non_atomic_counter_b = 0;

        std::vector<std::thread> threads;
        for (int tid = 0; tid < kThreads; ++tid) {
            threads.emplace_back([&] {
                McsQNode qnode;
                for (std::uint64_t i = 0; i < kIters; ++i) {
                    McsLock::McsGuard guard(mcs, qnode);
                    ++non_atomic_counter_a;
                    ++non_atomic_counter_b;
                }
            });
        }
        for (auto& t : threads) {
            t.join();
        }

        SYNC_CHECK(!mcs.is_contended());
        SYNC_CHECK(non_atomic_counter_a == kThreads * kIters);
        SYNC_CHECK(non_atomic_counter_b == kThreads * kIters);
    }
}

}  // namespace

int main() {
    test_rw_lock_mutual_exclusion_and_shared_readers();
    test_versioned_lock_protocol_and_stress();
    test_mcs_lock_handoff_and_stress();

    if (g_failures == 0) {
        std::cout << "[PASS] All OpalLock-Bench synchronization baseline tests passed.\n";
        return 0;
    }

    std::cerr << "[FAIL] " << g_failures << " synchronization test assertion(s) failed.\n";
    return 1;
}
