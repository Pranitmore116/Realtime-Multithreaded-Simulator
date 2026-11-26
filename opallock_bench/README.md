# OpalLock-Bench

**Operation-Aware Hybrid Synchronization Benchmark for Concurrent In-Memory Indexes (Phase 2 — Concurrent B+ Tree & Synchronization Baselines)**

Inspired by *"Opal: Operation-Aware Hybrid Locking for Modern In-Memory Indexes"* (VLDB 2026, RS3Lab).

> [!IMPORTANT]
> **Phase 2 Status:** The partitioned concurrent B+ Tree (`PartitionedBPlusTree`) and three independent synchronization baselines (`RwLock`, `VersionedLock`, `McsLock`), plus per-thread telemetry and correctness/stress tests, are now implemented. The OPAL-inspired hybrid lock (`OpalHybridLock`), YCSB/phase-shift benchmark harness, and result plotting remain scheduled for **Phases 3–5**. No benchmark performance numbers or CSV results exist yet.

---

## 1. Research Motivation & Problem Statement

Concurrent in-memory ordered indexes (such as B+ Trees) experience fundamentally different contention patterns depending on workload operation mixes and key skew:

- **Conventional Pessimistic Reader-Writer Locks (`RwLock`, `std::shared_mutex`)** permit concurrent reads via shared locks, but shared reader reference-count updates mutate a shared lock word on every read, causing cache-line bouncing on multi-core CPUs under read-heavy workloads.
- **Optimistic Version-Based Locks (`VersionedLock`)** eliminate shared-memory writes on the fast read path using version validation (`try_begin_read` / `validate_read`), yielding high read scalability under low write contention. However, concurrent updates or structural changes trigger validation retries and fallback reads, while writers still contend exclusively.
- **Queue-Based Exclusive Locks (`McsLock`)** (Mellor-Crummey & Scott) provide FIFO fairness and cache-local spinning on caller-owned `McsQNode` structures under heavy exclusive contention, eliminating global coherence storms, at the cost of disallowing concurrent readers.

To investigate these trade-offs rigorously, **OpalLock-Bench** distinguishes three synchronization provenance categories:

1. **Conventional Baseline Implementations (Implemented in Phase 2)**
   - `PessimisticRW` (`RwLock`): `std::shared_mutex`-backed shared/exclusive partition locking.
   - `OptimisticVersion` (`VersionedLock`): Atomic even/odd version-counter locking over `std::atomic` node payloads with bounded validation retries (`optimistic_max_retries`) and `std::shared_mutex` fallback (`FallbackReadGuard`), avoiding C++20 seqlock undefined behavior.
   - `McsExclusive` (`McsLock`): Genuine Mellor-Crummey & Scott FIFO queue spinlock with atomic tail exchange and local per-node spinning (exclusive access; no shared-read concurrency claimed).
2. **OPAL-Inspired Mechanisms (`OpalHybridLock`, Reserved for Phase 3)**
   - **Read-only lookups (`GET`, `RANGE_SCAN`)**: Optimistic version-based validation with zero shared-memory writes.
   - **Ordinary non-structural updates (`UPDATE`, non-splitting `INSERT`)**: Lightweight function-pointer-based update batching (`UpdateBatchTask`).
   - **Structural Modification Operations (`SMO` — splits, merges, rebalances)**: Traditional MCS queue-based exclusive locking (`SmoGuard` + `McsQNode`) coupled with version fencing.
3. **Original Project Extensions (`AdaptiveExtension`, Reserved for Later Phases)**
   - Any adaptive controller introduced in later phases for dynamic phase-shift workloads is an **original extension of OpalLock-Bench** and is strictly separated from the core OPAL-inspired mechanisms.

> We do **not** claim reproduction of the VLDB 2026 Opal paper in Phase 2; `OpalHybridLock` remains `StubOnly` until Phase 3.

---

## 2. System Architecture Diagram

OpalLock-Bench remains completely isolated from the root Python/Tkinter educational simulator:

```text
+-----------------------------------------------------------------------+
|  Existing Educational Simulator (Root Directory — Preserved Untouched) |
|  main.py  |  thread_models.py  |  synchronization.py  |  visualizer.py |
+-----------------------------------------------------------------------+
                   (Independent; zero shared runtime dependencies)

+-----------------------------------------------------------------------+
|                     opallock_bench/ (C++20 Research Engine)           |
+-----------------------------------------------------------------------+
|  CLI, YAML Spec & Telemetry                                           |
|  src/main.cpp <-- config/experiments.yaml (workload_config.cpp)       |
|  include/metrics/benchmark_metrics.hpp (PerThreadMetricsRegistry)     |
+-----------------------------------------------------------------------+
          |
          v
+-----------------------------------------------------------------------+
|  Partitioned Concurrent B+ Tree (include/index/bplus_tree.hpp/.cpp)   |
|  Deterministic Range Partitioning: partition_for_key(k) monotonic     |
|  Cross-partition RANGE_SCAN & bulk_load: ascending partition order    |
|  Stable per-partition node arena + stack-local split path             |
+-----------------------------------------------------------------------+
          |
          v
+-----------------------------------------------------------------------+
|  Synchronization Layer (include/locks/, src/locks/)                   |
|  [Phase 2 Implemented Baselines]                                      |
|   - RwLock           : std::shared_mutex SharedGuard / ExclusiveGuard |
|   - VersionedLock    : atomic version + atomic node payloads +        |
|                        retry limit + shared_mutex FallbackReadGuard   |
|   - McsLock          : tail_ exchange + local McsQNode spinning       |
|  [Phase 3 Target — Currently StubOnly]                                |
|   - OpalHybridLock   : optimistic read + fp update batch + MCS SMO    |
+-----------------------------------------------------------------------+
          |
          v
+-----------------------------------------------------------------------+
|  Correctness Suites & Future Analysis (Phases 2 / 4-5)                |
|  tests/: foundation_tests | bptree_tests | sync_tests |               |
|          concurrent_index_tests                                       |
|  Phases 4-5: YCSB sweep --> results/*.csv --> plot_results.py         |
+-----------------------------------------------------------------------+
```

### Node Layout, Partitioning, and Memory Safety Decisions

- **Node Layout:** `LeafNode` and `InternalNode` derive from `NodeBase` (`const bool is_leaf`, `std::atomic<std::uint32_t> count`) and allocate separate contiguous arrays (`keys`, `values` / `children`) sized `(capacity + 1)` (and `internal_capacity + 2` for children) once at node construction. Separating `keys` from `values` keeps binary-search key comparisons cache-dense, while sizing `(capacity + 1)` allows insert-before-split without temporary overflow buffers.
- **Range Partitioning & Deadlock Freedom:** Keys map monotonically via `partition_for_key(k) = min(k / partition_span, partition_count - 1)`. Single-key ops (`GET`, `UPDATE`, `INSERT`) lock a single partition; cross-partition `RANGE_SCAN` and `bulk_load` acquire partition locks in strictly ascending partition order (`0 -> 1 -> ... -> P-1`).
- **Data-Race-Free Optimistic Reads & Conservative Node Ownership:** All node fields accessed during optimistic traversal are `std::atomic` (`memory_order_acquire`/`release`), fenced by `VersionedLock`. Each partition retains node `std::unique_ptr`s in its internal arena until tree teardown or `bulk_load` replacement, preventing use-after-free without premature lock-free memory reclamation complexity.

---

## 3. Experimental Setup & Hardware Specifications

### Planned Experiment Matrix (`config/experiments.yaml`)

| Parameter | Planned Specification |
|---|---|
| **Initial Index Size** | `1,000,000` integer keys (`key_space_size = 2,000,000`) |
| **Thread Counts** | `1, 2, 4, 8, 16` |
| **Lock Modes** | `pessimistic_rw`, `optimistic_version`, `mcs_exclusive`, `opal_hybrid` |
| **Key Distributions** | `uniform`, `zipfian` (`theta = 0.99`) |
| **YCSB-A / B / E** | `50/50` GET/UPDATE; `95/5` GET/UPDATE; `95/5` RANGE_SCAN (`10–50`) / INSERT |
| **Dynamic Phase-Shift** | 3-phase sequence (`YCSB-B Zipfian` -> `YCSB-A Zipfian` -> `YCSB-E Uniform`) |
| **Timing & Repetitions** | Configurable `warmup_seconds` (`2s`), `measurement_seconds` (`5s`), `repetitions` (`3`) |

### Observed Development Environment Specifications

- **Operating System:** `Windows-10-10.0.26200-SP0` (`AMD64`; WSL2 `Ubuntu` distro present)
- **Processor:** `Intel64 Family 6 Model 126 Stepping 5, GenuineIntel` (`2` physical cores, `4` logical processors)
- **System Memory:** `7.77 GiB` RAM
- **Python Runtime:** Python `3.10.11` (`psutil 7.2.1`; `PyYAML` and `matplotlib` not installed)
- **C++20 / CMake Toolchain Status:** Not installed locally on Windows or inside WSL2 `Ubuntu` during Phases 1–2.

---

## 4. Embedded Benchmark Plots & Quantitative Takeaways

> **Status: PENDING (Phases 4–5).**
>
> Phase 2 implements the partitioned concurrent B+ Tree, synchronization baselines, and correctness/stress tests, **not** YCSB performance sweeps. Per project rules, **zero synthetic, simulated, or hardcoded benchmark numbers or plots are included**. Once Phases 4–5 are completed, [`analysis/plot_results.py`](analysis/plot_results.py) will generate:
>
> 1. **Figure 1 (Pending):** Throughput (`ops/sec`) vs. thread count (`1, 2, 4, 8, 16`).
> 2. **Figure 2 (Pending):** Tail latency (`p50`, `p95`, `p99`) under Uniform vs. Zipfian (`theta = 0.99`).
> 3. **Figure 3 (Pending):** Dynamic phase-shift throughput and contention dynamics over time.

---

## 5. One-Command Reproduction Steps

### Prerequisites

- **C++20 Compiler:** GCC 11+, Clang 14+, or MSVC 19.29+ (Visual Studio 2022)
- **CMake:** `>= 3.20` (with `ctest`)
- **Python:** `3.10+` (`matplotlib` needed in Phase 5)

### Linux / WSL One-Command Entrypoint & Sanitizer Builds

```bash
cd opallock_bench
chmod +x scripts/run_all.sh
./scripts/run_all.sh
```

Sanitizer verification on Linux / WSL (GCC or Clang):

```bash
# AddressSanitizer + UndefinedBehaviorSanitizer
OPALLOCK_BUILD_DIR=build-asan OPALLOCK_BUILD_TYPE=RelWithDebInfo OPALLOCK_ENABLE_ASAN=ON ./scripts/run_all.sh

# ThreadSanitizer
OPALLOCK_BUILD_DIR=build-tsan OPALLOCK_BUILD_TYPE=RelWithDebInfo OPALLOCK_ENABLE_TSAN=ON ./scripts/run_all.sh
```

### Windows PowerShell Build & Verification Commands

```powershell
cd opallock_bench
cmake -S . -B build
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\opallock_bench.exe --config config\experiments.yaml --validate-only
python analysis\plot_results.py --check
```

*(MSVC also supports `-DOPALLOCK_ENABLE_ASAN=ON` on x64; ThreadSanitizer and UBSan require GCC or Clang on Linux/WSL.)*

---

## 6. Limitations & Threats to Validity

1. **Unverified Local Build & Sanitizers:** Neither `cmake` nor a C++20 compiler (`g++`, `clang++`, `cl`) is installed on this host or WSL2 `Ubuntu`; compilation, CTest execution (`opallock_foundation_tests`, `opallock_bptree_tests`, `opallock_sync_tests`, `opallock_concurrent_index_tests`), and ASan/UBSan/TSan runs remain to be executed in an environment with a C++20 toolchain.
2. **Partition-Level Synchronization Granularity:** Phase 2 synchronizes at partition granularity (`partition_count` independent subtrees) rather than per-node lock coupling; Phase 3 will introduce finer operation-aware `OpalHybridLock` mechanisms.
3. **Conservative Node Reclamation:** Nodes allocated inside each partition's arena are retained until `PartitionedBPlusTree` destruction or `bulk_load()` replacement (safe because `DELETE` is not part of the Phase 2–4 workload set; epoch-based reclamation would be required before supporting arbitrary node deletion).
4. **Hardware Concurrency Ceiling:** Local development machine has `2` physical / `4` logical cores; scaling runs at `8` and `16` threads will oversubscribe unless run on higher-core hardware.
5. **OPAL Hybrid & YCSB Harness Deferred:** `OpalHybridLock` remains `StubOnly` until Phase 3, and timed YCSB/phase-shift CSV generation belongs to Phase 4.
