# OpalLock-Bench

**Operation-Aware Hybrid Synchronization Benchmark for Concurrent In-Memory Indexes (Phase 3 — OPAL-Inspired Hybrid Synchronization & Adaptive Extension)**

Inspired by *"Opal: Operation-Aware Hybrid Locking for Modern In-Memory Indexes"* (VLDB 2026, RS3Lab).

> [!IMPORTANT]
> **Phase 3 Status:** The partitioned concurrent B+ Tree (`PartitionedBPlusTree`), three synchronization baselines (`RwLock`, `VersionedLock`, `McsLock`), the **OPAL-inspired hybrid lock** (`OpalHybridLock` + `UpdateBatcher`), and the **original `AdaptivePhaseController` extension** are implemented with dedicated correctness/linearizability test suites. YCSB / dynamic phase-shift benchmark execution and plotting remain scheduled for **Phases 4–5**. No benchmark performance numbers or CSV results exist yet.

---

## 1. Research Motivation & Problem Statement

Concurrent in-memory ordered indexes (such as B+ Trees) experience fundamentally different contention patterns depending on workload operation mixes and key skew:

- **Conventional Pessimistic Reader-Writer Locks (`RwLock`, `std::shared_mutex`)** permit concurrent reads via shared locks, but shared reader reference-count updates mutate a shared lock word on every read, causing cache-line bouncing on multi-core CPUs under read-heavy workloads.
- **Optimistic Version-Based Locks (`VersionedLock`)** eliminate shared-memory writes on the fast read path using version validation (`try_begin_read` / `validate_read`), yielding high read scalability under low write contention, while retrying or falling back under concurrent writes.
- **Queue-Based Exclusive Locks (`McsLock`)** (Mellor-Crummey & Scott) provide FIFO fairness and cache-local spinning on caller-owned `McsQNode` structures under heavy exclusive contention, at the cost of disallowing concurrent readers.

To address these trade-offs without forcing every operation through one uniform synchronization mechanism, **OpalLock-Bench** strictly distinguishes three provenance categories:

1. **Conventional Baseline Implementations (Implemented in Phase 2)**
   - `PessimisticRW` (`RwLock`): `std::shared_mutex`-backed shared/exclusive partition locking.
   - `OptimisticVersion` (`VersionedLock`): Atomic even/odd version-counter locking over `std::atomic` node payloads with bounded validation retries and `std::shared_mutex` fallback (`FallbackReadGuard`).
   - `McsExclusive` (`McsLock`): Mellor-Crummey & Scott FIFO queue spinlock with atomic tail exchange and local spinning.
2. **OPAL-Inspired Operation-Aware Hybrid Design (`OpalHybridLock`, Implemented in Phase 3)**
   - **Mechanism A — Optimistic Version-Based Reads (`GET`, `RANGE_SCAN`):** Zero-write optimistic version validation over `std::atomic` node fields with bounded retries and `FallbackReadGuard`.
   - **Mechanism B — Lightweight Function-Pointer Update Batching (`UPDATE`):** Bounded lock-free MPSC `UpdateBatcher` ring (`try_enqueue`, `UpdateBatchTask::apply_fn`) combined by a single elected combiner that raises `version_` odd once per batch, applies function pointers in strict FIFO order, publishes the even `version_` before waking waiters (atomic batch visibility), and supports bounded backpressure + safe shutdown.
   - **Mechanism C — MCS Queue Locking for SMOs (`INSERT` overflows):** Non-splitting `INSERT`s use a lightweight `NonSmoWriteGuard` without touching the MCS queue; only leaf overflows (`count >= leaf_capacity`) escalate to `SmoGuard` (`McsLock`) for FIFO structural modification coordination (`leaf_splits`, `internal_splits`, `root_splits`).
3. **Original Project Extension (`AdaptivePhaseController`, Implemented in Phase 3)**
   - Toggleable via `LockMode::AdaptiveExtension` or `AdaptiveControllerConfig::enabled` (disabled by default for `LockMode::OpalHybrid`).
   - Monitors optimistic abort rate, write ratio, batch queue depth, average batch size, SMO frequency, and lock wait time to shift between `LowContention`, `ModerateContention`, and `HighContention` policies using hysteresis bands and cooldown timers — **without altering mutual exclusion or consistency invariants**.

> **Research Integrity Note:** `OpalHybridLock` implements an OPAL-inspired architecture adapted to our partitioned C++20 B+ Tree (data-race-free `std::atomic` node payloads + partition-scoped coordination) rather than claiming byte-for-byte reproduction of the original VLDB 2026 RS3Lab codebase.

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
|  CLI, YAML Spec, Telemetry & Original Adaptive Extension              |
|  src/main.cpp <-- config/experiments.yaml (workload_config.cpp)       |
|  PerThreadMetricsRegistry  <--  AdaptivePhaseController (Optional)    |
+-----------------------------------------------------------------------+
          |
          v
+-----------------------------------------------------------------------+
|  Partitioned Concurrent B+ Tree (include/index/bplus_tree.hpp/.cpp)   |
|  Range Partitioning + Ascending Partition Lock Order (Deadlock-Free)  |
+-----------------------------------------------------------------------+
          |
          +--> Baselines: RwLock | VersionedLock | McsLock
          |
          `--> OPAL-Inspired Hybrid (OpalHybridLock):
               [Path A: GET / RANGE_SCAN] -> Optimistic Version + Fallback
               [Path B: UPDATE]           -> Lock-Free UpdateBatcher Ring
                                             -> Combiner -> data_gate_
               [Path C: INSERT]
                  |-- fits in leaf  ----> NonSmoWriteGuard (data_gate_)
                  `-- leaf full     ----> SmoGuard (smo_mcs_lock_ -> data_gate_)
```

### Synchronization & Linearization Guarantees

- **Deadlock-Free Lock Hierarchy:** `smo_mcs_lock_` -> `data_gate_` (unique); `combiner_active_` -> `data_gate_` (unique); `data_gate_` is always a leaf in the lock order. Cross-partition scans/bulk-loads lock partitions in strictly ascending index order (`0 -> 1 -> ... -> P-1`).
- **Linearization Points:**
  - `GET`: Atomic version validation window `[try_begin_read, validate_read]` (or `FallbackReadGuard`).
  - `UPDATE`: Combiner's atomic commit epoch (`version_` odd -> apply batch -> `version_` even) before `submit_update_and_wait` wakes callers.
  - `INSERT`: `NonSmoWriteGuard` (when fitting in leaf) or `SmoGuard` (when splitting), committed before `version_` transitions back to even.
  - `RANGE_SCAN`: Point-in-time snapshot across all touched partitions (re-validating all touched tokens or falling back to ascending shared `FallbackReadGuard`s).

---

## 3. Experimental Setup & Hardware Specifications

### Planned Experiment Matrix (`config/experiments.yaml`)

| Parameter | Planned Specification |
|---|---|
| **Initial Index Size** | `1,000,000` integer keys (`key_space_size = 2,000,000`) |
| **Thread Counts** | `1, 2, 4, 8, 16` |
| **Lock Modes** | `pessimistic_rw`, `optimistic_version`, `mcs_exclusive`, `opal_hybrid` (+ `adaptive_extension`) |
| **Key Distributions** | `uniform`, `zipfian` (`theta = 0.99`) |
| **YCSB-A / B / E** | `50/50` GET/UPDATE; `95/5` GET/UPDATE; `95/5` RANGE_SCAN (`10–50`) / INSERT |
| **Dynamic Phase-Shift** | 3-phase sequence (`YCSB-B Zipfian` -> `YCSB-A Zipfian` -> `YCSB-E Uniform`) |
| **Timing & Repetitions** | Configurable `warmup_seconds` (`2s`), `measurement_seconds` (`5s`), `repetitions` (`3`) |

### Observed Development Environment Specifications

- **Operating System:** `Windows-10-10.0.26200-SP0` (`AMD64`; WSL2 `Ubuntu` distro present)
- **Processor:** `Intel64 Family 6 Model 126 Stepping 5, GenuineIntel` (`2` physical cores, `4` logical processors)
- **System Memory:** `7.77 GiB` RAM
- **Python Runtime:** Python `3.10.11` (`psutil 7.2.1`; `PyYAML` and `matplotlib` not installed)
- **C++20 / CMake Toolchain Status:** Not installed locally on Windows or inside WSL2 `Ubuntu` during Phases 1–3.

---

## 4. Embedded Benchmark Plots & Quantitative Takeaways

> **Status: PENDING (Phases 4–5).**
>
> Phase 3 implements OPAL-inspired hybrid synchronization, `AdaptivePhaseController`, and correctness/linearizability verification, **not** YCSB performance sweeps. Per project rules, **zero synthetic, simulated, or hardcoded benchmark numbers or plots are included**. Once Phases 4–5 are completed, [`analysis/plot_results.py`](analysis/plot_results.py) will generate:
>
> 1. **Figure 1 (Pending):** Throughput (`ops/sec`) vs. thread count (`1, 2, 4, 8, 16`) comparing baselines, OPAL-inspired hybrid, and adaptive extension.
> 2. **Figure 2 (Pending):** Tail latency (`p50`, `p95`, `p99`) under Uniform vs. Zipfian (`theta = 0.99`) contention.
> 3. **Figure 3 (Pending):** Dynamic phase-shift throughput and adaptive controller state transitions over time.

---

## 5. One-Command Reproduction Steps

### Linux / WSL One-Command Entrypoint & Sanitizer Builds

```bash
cd opallock_bench
chmod +x scripts/run_all.sh
./scripts/run_all.sh
```

Sanitizer verification on Linux / WSL (GCC 11+ or Clang 14+):

```bash
OPALLOCK_BUILD_DIR=build-asan OPALLOCK_BUILD_TYPE=RelWithDebInfo OPALLOCK_ENABLE_ASAN=ON ./scripts/run_all.sh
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

---

## 6. Limitations & Threats to Validity

1. **Unverified Local Compilation & Sanitizers:** Neither `cmake` nor a C++20 compiler (`g++`, `clang++`, `cl`) is installed on this host or WSL2 `Ubuntu`; compilation, CTest execution (`opallock_foundation_tests`, `opallock_bptree_tests`, `opallock_sync_tests`, `opallock_concurrent_index_tests`, `opallock_hybrid_sync_tests`), and ASan/UBSan/TSan runs must be verified in a C++20 environment.
2. **Partition-Level vs. Per-Node Hybrid Latches:** `OpalHybridLock` coordinates per range partition (`partition_count` partitions) rather than per B+ Tree leaf node, trading per-leaf latch granularity for clean partition arena safety and zero parent pointers.
3. **Conservative Arena Reclamation:** Nodes are freed on `bulk_load()` replacement or `PartitionedBPlusTree` destruction; epoch-based reclamation is not yet needed because `DELETE` is absent from the YCSB-A/B/E/phase-shift scope.
4. **Hardware Concurrency Ceiling:** Local development host has `2` physical / `4` logical cores; multi-core scaling at `8` and `16` threads will oversubscribe unless run on ≥16-core hardware.
5. **YCSB Harness & Plotting Pending:** Timed workload generation, Zipfian generators, CSV output logging, and plot rendering are deferred to Phases 4–5.
