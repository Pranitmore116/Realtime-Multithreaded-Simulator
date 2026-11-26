# OpalLock-Bench

**Operation-Aware Hybrid Synchronization Benchmark for Concurrent In-Memory Indexes (Phase 1 Foundation)**

Inspired by *"Opal: Operation-Aware Hybrid Locking for Modern In-Memory Indexes"* (VLDB 2026, RS3Lab).

> [!IMPORTANT]
> **Phase 1 Status:** This directory currently establishes the C++20 architecture, synchronization and index interfaces, YAML experiment specifications, and foundation tests. Production lock implementations, the partitioned B+ Tree, YCSB workload execution, and measured results are scheduled for **Phases 2–5**. No benchmark performance results exist yet.

---

## 1. Research Motivation & Problem Statement

Concurrent in-memory ordered indexes (such as B+ Trees) experience fundamentally different contention patterns depending on workload operation mixes and key skew:

- **Conventional Pessimistic Reader-Writer Locks (`RwLock`)** allow concurrent reads via shared locks, but shared reader counter updates mutate a shared cache line on every read, causing severe cache-line bouncing on multi-core CPUs under read-heavy workloads.
- **Optimistic Version-Based Locks (`VersionedLock`)** eliminate shared-memory writes on the read path using version validation (`try_begin_read` / `validate_read`), yielding high read scalability when contention is low. However, frequent updates or structural changes trigger validation retries and aborts, while writers still contend for exclusive access.
- **Queue-Based Exclusive Locks (`McsLock`)** (Mellor-Crummey & Scott) provide FIFO fairness and cache-local spinning on per-thread `McsQNode` structures under heavy write contention, avoiding global coherence storms, but disallow concurrent reads.

To address these trade-offs without treating every operation uniformly, **OpalLock-Bench** investigates **operation-aware hybrid synchronization**, distinguishing three synchronization provenance categories rigorously:

1. **Conventional Baseline Implementations**
   - `PessimisticRW` (`RwLock`): Traditional shared/exclusive locking.
   - `OptimisticVersion` (`VersionedLock`): Traditional optimistic version-counter locking with validation retry.
   - `McsExclusive` (`McsLock`): Traditional FIFO queue-based exclusive spinlock.
2. **OPAL-Inspired Mechanisms (`OpalHybridLock`)**
   - **Read-only lookups (`GET`, `RANGE_SCAN`)**: Optimistic version-based validation with zero shared-memory writes.
   - **Ordinary non-structural updates (`UPDATE`, non-splitting `INSERT`)**: Lightweight function-pointer-based update batching (`UpdateBatchTask`), allowing updaters to delegate compact mutation callbacks without full reader-writer stalls.
   - **Structural Modification Operations (`SMO` — splits, merges, rebalances)**: Traditional MCS queue-based exclusive locking (`SmoGuard` + `McsQNode`) coupled with version fencing so concurrent optimistic readers detect structural changes safely.
3. **Original Project Extensions (`AdaptiveExtension`, planned for later phases)**
   - Any adaptive controller introduced in later phases to react to dynamic phase-shift workloads is an **original extension of OpalLock-Bench** and is strictly separated from the core OPAL-inspired mechanisms.

> We do **not** claim faithful reproduction of the VLDB 2026 Opal paper in Phase 1; paper-aligned evaluation awaits full implementation and validation of all three mechanisms and concurrent index invariants in Phases 2–4.

---

## 2. System Architecture Diagram

OpalLock-Bench is completely isolated from the repository's root Python/Tkinter educational simulator and follows a layered C++20 architecture:

```text
+-----------------------------------------------------------------------+
|  Existing Educational Simulator (Root Directory — Preserved Untouched) |
|  main.py  |  thread_models.py  |  synchronization.py  |  visualizer.py |
+-----------------------------------------------------------------------+
                   (Independent; zero shared runtime dependencies)

+-----------------------------------------------------------------------+
|                     opallock_bench/ (C++20 Research Engine)           |
+-----------------------------------------------------------------------+
|  CLI & Config Layer                                                   |
|  src/main.cpp  <--  config/experiments.yaml  (workload_config.hpp)    |
+-----------------------------------------------------------------------+
          |
          v
+-----------------------------------------------------------------------+
|  Index Abstraction Layer (include/index/)                             |
|  IConcurrentIndex: GET | UPDATE | INSERT | RANGE_SCAN | bulk_load     |
|     `--> PartitionedBPlusTree (Phase 3 target: ~1M integer keys)      |
+-----------------------------------------------------------------------+
          |
          v
+-----------------------------------------------------------------------+
|  Operation-Aware Lock Layer (include/locks/)                          |
|  +------------------+  +-------------------+  +--------------------+  |
|  | RwLock           |  | VersionedLock     |  | McsLock            |  |
|  | (Shared/Excl.)   |  | (Optimistic+Write)|  | (FIFO McsQNode)    |  |
|  +------------------+  +-------------------+  +--------------------+  |
|  +-----------------------------------------------------------------+  |
|  | OpalHybridLock (Operation-Aware Hybrid)                         |  |
|  |  - OptimisticRead   -> VersionToken validation                  |  |
|  |  - BatchedUpdate    -> Function-pointer UpdateBatchTask queue   |  |
|  |  - StructuralMod    -> MCS SmoGuard + version fencing           |  |
|  +-----------------------------------------------------------------+  |
+-----------------------------------------------------------------------+
          |
          v
+-----------------------------------------------------------------------+
|  Telemetry & Analysis (Phases 4-5)                                    |
|  benchmark_metrics.hpp  -->  results/*.csv  -->  plot_results.py      |
|                                                  `--> figures/*.png   |
+-----------------------------------------------------------------------+
```

---

## 3. Experimental Setup & Hardware Specifications

### Planned Experiment Matrix (`config/experiments.yaml`)

All planned parameters are declared declaratively in [`config/experiments.yaml`](config/experiments.yaml) and validated by the C++20 configuration loader:

| Parameter | Planned Specification |
|---|---|
| **Initial Index Size** | `1,000,000` integer keys (`key_space_size = 2,000,000`) |
| **Thread Counts** | `1, 2, 4, 8, 16` |
| **Lock Modes** | `pessimistic_rw`, `optimistic_version`, `mcs_exclusive`, `opal_hybrid` |
| **Key Distributions** | `uniform`, `zipfian` (`theta = 0.99`) |
| **YCSB-A** | `50%` GET, `50%` UPDATE |
| **YCSB-B** | `95%` GET, `5%` UPDATE |
| **YCSB-E** | `95%` RANGE_SCAN (`10–50` keys), `5%` INSERT |
| **Dynamic Phase-Shift** | 3-phase sequence (`YCSB-B Zipfian` -> `YCSB-A Zipfian` -> `YCSB-E Uniform`) |
| **Timing & Repetitions** | Configurable `warmup_seconds` (`2s`), `measurement_seconds` (`5s`), `repetitions` (`3`) |

### Observed Development Environment Specifications

Inspected during Phase 1 repository audit:

- **Operating System:** `Windows-10-10.0.26200-SP0` (`Microsoft Windows NT 10.0.26200.0`, `AMD64`; WSL2 `Ubuntu` installed)
- **Processor:** `Intel64 Family 6 Model 126 Stepping 5, GenuineIntel` (`2` physical cores, `4` logical processors)
- **System Memory:** `7.77 GiB` RAM
- **Python Runtime:** Python `3.10.11` (`psutil 7.2.1`; `PyYAML` and `matplotlib` not yet installed)
- **C++20 / CMake Toolchain Status:** Not yet installed on either the Windows host or inside WSL2 `Ubuntu` during Phase 1 (`cmake`, `g++`, `clang++`, `cl` absent on `PATH`).

---

## 4. Embedded Benchmark Plots & Quantitative Takeaways

> **Status: PENDING (Phase 1 Foundation Only).**
>
> No benchmark implementations or performance runs exist in Phase 1. Per project engineering policy, **zero synthetic, simulated, or hardcoded results or plots are included**. Once Phases 2–5 are completed, [`analysis/plot_results.py`](analysis/plot_results.py) will generate all three figures strictly from real measurements logged under `results/*.csv`:
>
> 1. **Figure 1 (Pending):** Throughput (`ops/sec`) vs. thread count (`1, 2, 4, 8, 16`) across YCSB-A, YCSB-B, and YCSB-E.
> 2. **Figure 2 (Pending):** Tail latency (`p50`, `p95`, `p99`) under Uniform vs. Zipfian (`theta = 0.99`) contention.
> 3. **Figure 3 (Pending):** Dynamic phase-shift throughput and retry/batching dynamics over time.

---

## 5. One-Command Reproduction Steps

### Prerequisites

- **C++20 Compiler:** GCC 11+, Clang 14+, or MSVC 19.29+ (Visual Studio 2022)
- **CMake:** `>= 3.20` (with `ctest`)
- **Python:** `3.10+` (`matplotlib` will be needed in Phase 5 for plotting; `analysis/plot_results.py --check` runs with standard library only)

### Linux / WSL One-Command Entrypoint

```bash
cd opallock_bench
chmod +x scripts/run_all.sh
./scripts/run_all.sh
```

Or step by step in Linux / WSL:

```bash
cd opallock_bench
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/opallock_bench --config config/experiments.yaml --validate-only
python3 analysis/plot_results.py --check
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

*(For single-config MinGW/Ninja generators on Windows, pass `-DCMAKE_BUILD_TYPE=Release` at configure time and run `.\build\opallock_bench.exe`.)*

---

## 6. Limitations & Threats to Validity

1. **Phase 1 Interface-Only Scope:** All lock classes (`RwLock`, `VersionedLock`, `McsLock`, `OpalHybridLock`) and `PartitionedBPlusTree` are explicitly stubbed (`ImplementationStatus::StubOnly`). Calling locking guards throws `std::logic_error`, and index methods return `IndexStatus::NotImplemented`.
2. **Unverified C++20 Build on Host Machine:** Because neither CMake (`>= 3.20`) nor a C++20 compiler (`g++`, `clang++`, `cl`) was available on the Windows host or WSL2 `Ubuntu` during Phase 1, compilation and `ctest` execution could not yet be run in this environment and must be verified using the commands in Section 5 once a toolchain is installed.
3. **Hardware Concurrency Ceiling:** The inspected development machine has `2` physical cores (`4` logical threads). Planned `8`- and `16`-thread runs will encounter OS scheduler oversubscription unless executed on a workstation/server with at least 16 hardware threads.
4. **Memory Reclamation Deferred:** Safe concurrent node reclamation (e.g., epoch-based reclamation) for optimistic readers during SMOs is deferred to Phase 3 alongside the B+ Tree implementation.
5. **Analysis Plotting Dependency:** `analysis/plot_results.py --check` runs with standard library modules only, whereas full plot rendering in Phase 5 will require `matplotlib`.
