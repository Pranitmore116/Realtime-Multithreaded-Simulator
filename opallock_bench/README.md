# OpalLock-Bench

**Operation-Aware Hybrid Synchronization Benchmark for Concurrent In-Memory Indexes (Phase 4 — Benchmark Harness, YCSB Workloads & Measurement Pipeline)**

Inspired by *"Opal: Operation-Aware Hybrid Locking for Modern In-Memory Indexes"* (VLDB 2026, RS3Lab).

> [!IMPORTANT]
> **Phase 4 Status:** The configurable CLI benchmark harness, YCSB-style workloads (`Workload A`, `Workload B`, custom scan-heavy `Workload E`, and `Phase-Shift`), `Uniform` / `Zipfian` / hot-key generators, sequential `std::map` correctness validator, per-thread latency/metric instrumentation, hardware metadata collector, and structured CSV logging (`results/raw/`, `results/summary/`, `results/configs/`, `results/logs/`) are implemented. Final plots and statistical analysis belong to **Phase 5**. No fabricated benchmark numbers or plots exist.

---

## 1. Research Motivation & Problem Statement

Concurrent in-memory ordered indexes (such as B+ Trees) experience fundamentally different contention patterns across read-heavy, update-heavy, scan-heavy, and dynamic phase-shift workloads:

- **`std::shared_mutex` Pessimistic Reader-Writer Baseline (`PessimisticRW` / `RwLock`):** Permits concurrent readers, but mutates shared lock state on every read.
- **Optimistic Version-Based Baseline (`OptimisticVersion` / `VersionedLock`):** Uses atomic even/odd version checks over `std::atomic` node fields with bounded retries and `std::shared_mutex` fallback (`FallbackReadGuard`), eliminating C++20 seqlock UB while paying retry/fallback penalties under write skew.
- **MCS Queue-Lock Baseline (`McsExclusive` / `McsLock`):** Mellor-Crummey & Scott FIFO queue lock with local spinning on caller-owned `McsQNode`s (exclusive synchronization; no shared-read concurrency claimed).
- **OPAL-Inspired Operation-Aware Hybrid Design (`OpalHybrid` / `OpalHybridLock`):**
  1. Optimistic version-based validation for read-only lookups (`GET`, `RANGE_SCAN`).
  2. Lightweight function-pointer-based update batching (`UpdateBatcher`, bounded lock-free MPSC ring + combiner commit) for `UPDATE`.
  3. MCS queue locking (`SmoGuard`) for structural modifications (`INSERT` splits), while non-splitting `INSERT`s use a lightweight `NonSmoWriteGuard` without acquiring the MCS queue.
- **Original Project Extension (`AdaptiveExtension` / `AdaptivePhaseController`):** A project-specific controller (toggleable via `--adaptive true/false` or `LockMode::AdaptiveExtension`, disabled by default in `OpalHybrid`) that adapts batch size, optimistic retry limit, and bounded backpressure across workload phase shifts using hysteresis and cooldown without altering synchronization correctness.

> **Research Integrity Distinction:** `OpalHybridLock` implements an OPAL-inspired architecture tailored to our partitioned C++20 B+ Tree rather than claiming byte-for-byte reproduction of the original VLDB 2026 RS3Lab implementation. `AdaptivePhaseController` is explicitly an original project extension.

---

## 2. System Architecture Diagram

```text
+-----------------------------------------------------------------------+
|  Existing Educational Simulator (Root Directory — Preserved Untouched) |
|  main.py  |  thread_models.py  |  synchronization.py  |  visualizer.py |
+-----------------------------------------------------------------------+
                   (Independent; zero shared runtime dependencies)

+-----------------------------------------------------------------------+
|                     opallock_bench/ (C++20 Benchmark)                 |
+-----------------------------------------------------------------------+
|  CLI & Config Layer                                                   |
|  src/main.cpp  <--  CLI flags / config/experiments.yaml               |
|  environment_info.cpp (OS, CPU, RAM, compiler, git commit, affinity)  |
+-----------------------------------------------------------------------+
          |
          v
+-----------------------------------------------------------------------+
|  Benchmark & Validation Pipeline (benchmarks/)                        |
|  correctness_validator.cpp: std::map equivalence + pre/post checks    |
|  key_generator.cpp: Uniform | Zipfian (Gray + Feistel) | Hot-Region   |
|  workload_driver.cpp: Workload A | B | E (custom) | Phase-Shift       |
|  benchmark_runner.cpp: Warm-up -> Barrier -> Measure -> Latency/CSV   |
+-----------------------------------------------------------------------+
          |
          v
+-----------------------------------------------------------------------+
|  Partitioned B+ Tree + Synchronization Modes + Per-Thread Metrics     |
|  PessimisticRW | OptimisticVersion | McsExclusive |                   |
|  OpalHybrid (OPAL-Inspired) | AdaptiveExtension (Original Extension)  |
+-----------------------------------------------------------------------+
          |
          v
+-----------------------------------------------------------------------+
|  Structured Experimental Artifacts (opallock_bench/results/)          |
|  raw/<run_id>_raw.csv | summary/<run_id>_summary.csv                  |
|  configs/<run_id>_config.yaml | logs/<run_id>_adaptive_transitions.csv|
+-----------------------------------------------------------------------+
```

---

## 3. Experimental Setup & Hardware Specifications

### Workload Definitions & Operation Proportions

| Workload | Proportions | Notes |
|---|---|---|
| **Workload A (`--workload A`)** | `50% GET`, `50% UPDATE` | Update-heavy point workload. |
| **Workload B (`--workload B`)** | `95% GET`, `5% UPDATE` | Read-mostly point workload. |
| **Workload E (`--workload E`)** | `95% RANGE_SCAN`, `5% INSERT` | **Scan-heavy custom profile** (configurable scan length, default `20`; explicitly NOT claimed as an exact reproduction of every detail of the original YCSB Workload E). |
| **Phase-Shift (`--workload phase-shift`)** | Phase 1: `95% GET`, `5% UPDATE` -> Phase 2: `10% GET`, `90% UPDATE` | Transitions at `phase_switch_fraction` (default `0.5`); Phase 2 concentrates accesses on a configurable hot-key region (`--hot-start`, `--hot-size`, `--hot-prob`). |

### Key Distribution Methodology (`key_generator.hpp/.cpp`)

- **Key Domain Layout (`KeyDomainLayout`):** Initial `dataset_size` keys map to `i * 16` (`key_space_size = dataset_size * 16`), leaving interleaved slots for collision-free `INSERT`s across all partitions.
- **Uniform:** Per-thread `std::mt19937_64` (`seed ^ ((tid + 1) * golden_ratio)`) with `std::uniform_int_distribution`.
- **Zipfian (`--distribution zipfian --theta 0.99`):** Genuine Gray et al. fast inversion over exact precomputed `zeta(N, theta)` (`0.0 < theta < 1.0`, `O(N)` one-time setup), wrapped in a bijective 4-round Feistel cycle-walking permutation so hot ranks spread deterministically across partitions rather than clustering solely in Partition 0 (unscrambled rank order is toggleable for distribution unit tests).
- **Hot-Key Region (Phase-Shift Phase 2):** Samples within `[hot_region_start, hot_region_start + hot_region_size)` with probability `hot_access_probability` (default `0.90`).

### Configuration Options & Defaults

Default experimental baseline: `dataset_size = 1,000,000`, `thread_counts = {1, 2, 4, 8, 16}`, `range_scan_length = 20`, `warmup = 10s`, `duration = 30s`, `repetitions = 5`, `seed = 42`. All parameters are overridable via CLI (`--help`) or `config/experiments.yaml`.

### Measurement Methodology, Latency & Metrics Definitions

- **Pre- and Post-Run Validation (`correctness_validator.cpp`):** Excluded strictly from timed intervals. Pre-run checks `bulk_load` count, invariants, and 32 deterministic spot lookups; `--validate-correctness` runs an isolated 500-op equivalence check against `std::map<Key, Value>`. Post-run checks worker error count, exact final key count (`dataset_size + total_inserts`), and `verify_invariants()`.
- **Synchronized Warm-Up & Measurement (`benchmark_runner.cpp`):** Workers coordinate via `PhaseBarrier` across: Setup -> Warm-up -> Metrics Reset -> Monotonic Timed Measurement (`std::chrono::steady_clock`) -> Clean Join -> Post Validation.
- **Low-Overhead Metrics & Latency Estimation:** Per-thread `AlignedThreadMetricsSlot` counters avoid shared atomic hot-path contention. Latency percentiles (`p50`, `p95`, `p99`, `mean`, `max`) are computed from preallocated per-thread vectors (`max_latency_samples_per_thread = 100,000`) populated via strided sampling (`--latency-stride`, default `64`) with deterministic Algorithm R reservoir fallback (explicitly documented as sampled percentile estimates).
- **Adaptive Controller Telemetry:** Records enabled/disabled status, transition count, nanosecond time in `LOW_CONTENTION` / `MODERATE_CONTENTION` / `HIGH_CONTENTION`, transition timestamps relative to measurement start, and exact `trigger_reason` strings in `results/logs/<run_id>_adaptive_transitions.csv`.

### Raw CSV Schema & Output Layout

Never overwrites existing files (generates unique `run_id` per invocation):
- `results/raw/<run_id>_raw.csv`: 1 row per repetition (`run_id`, `timestamp_iso8601`, `is_smoke_test`, `run_status`, `failure_reason`, `lock_mode`, `lock_provenance`, `adaptive_enabled`, `workload`, `thread_count`, `dataset_size`, `key_distribution`, `zipf_theta`, `range_scan_length`, `random_seed`, `warmup_seconds`, `target_measurement_seconds`, `actual_elapsed_seconds`, `repetition_index`, `total_operations`, `throughput_ops_per_sec`, `throughput_mops`, `latency_samples`, `latency_sample_stride`, `mean_ns`, `p50_ns`, `p95_ns`, `p99_ns`, `max_ns`, synchronization counters, adaptive state durations, and hardware/build metadata).
- `results/summary/<run_id>_summary.csv`: Per-configuration aggregate means (`mean_throughput_ops_sec`, `min/max`, `mean_p50/p95/p99_ns`, `mean_avg_batch_size`, `total_smo_count`, `valid_repetitions`, `failed_repetitions`).
- `results/configs/<run_id>_config.yaml`: Exact run configuration + detected host metadata snapshot.
- `results/logs/<run_id>_adaptive_transitions.csv` & `<run_id>_failures.log` (when failures occur).

### Hardware Metadata Collection & Development Host Specs

`environment_info.cpp` detects OS/kernel, CPU model, physical/logical core count, total RAM, compiler/C++ standard, build type, optimization flags, Git SHA, CPU frequency governor (Linux), and records `cpu_affinity = "not_pinned"` (any undetectable field records `"unknown"` rather than guessing).

Observed development machine:
- **OS:** `Windows-10-10.0.26200-SP0` (`AMD64`; WSL2 `Ubuntu` installed)
- **CPU:** `Intel64 Family 6 Model 126 Stepping 5, GenuineIntel` (`2` physical cores, `4` logical processors)
- **RAM:** `7.77 GiB`
- **C++20 / CMake Toolchain:** Not installed locally during Phases 1–4.

---

## 4. Embedded Benchmark Plots & Quantitative Takeaways

> **Status: PENDING (Phase 5).**
>
> Phase 4 implements the measurement harness and CSV generation pipeline; **no full benchmark experiments have been executed on this machine yet**, and **zero synthetic numbers or plots are included**. Plot generation (`analysis/plot_results.py`) and quantitative interpretation will be finalized in Phase 5 from real measured CSVs.

---

## 5. One-Command Reproduction Steps

### Linux / WSL Build, Tests, and Example CLI Runs

```bash
cd opallock_bench
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# Validate configuration & sequential std::map equivalence
./build/opallock_bench --config config/experiments.yaml --validate-only
./build/opallock_bench --validate-correctness --seed 42

# Example benchmark commands
./build/opallock_bench --workload A --threads 8 --distribution zipfian --seed 42
./build/opallock_bench --workload phase-shift --threads 8 --duration 60 --adaptive true

# Labeled short smoke test
./build/opallock_bench --smoke --workload all --threads 1,2 --distribution zipfian --seed 42
```

Sanitizer builds (Linux / WSL with GCC 11+ or Clang 14+):

```bash
OPALLOCK_BUILD_DIR=build-asan OPALLOCK_BUILD_TYPE=RelWithDebInfo OPALLOCK_ENABLE_ASAN=ON ./scripts/run_all.sh
OPALLOCK_BUILD_DIR=build-tsan OPALLOCK_BUILD_TYPE=RelWithDebInfo OPALLOCK_ENABLE_TSAN=ON ./scripts/run_all.sh
```

### Windows PowerShell Build & Verification

```powershell
cd opallock_bench
cmake -S . -B build
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
.\build\Release\opallock_bench.exe --smoke --workload A --threads 2 --distribution zipfian --seed 42
```

---

## 6. Limitations & Threats to Validity

1. **Unverified Local C++ Compilation & Execution:** Neither `cmake` nor a C++20 compiler (`g++`, `clang++`, `cl`) is installed on this host or WSL2 `Ubuntu`; compilation, CTest execution (`OpalLock.BenchmarkHarnessTests` and all prior suites), sanitizers, and live CSV generation remain unverified locally.
2. **Host Concurrency Ceiling:** Local development machine has 2 physical / 4 logical cores; 8- and 16-thread sweeps will oversubscribe unless run on higher-core hardware.
3. **No Thread Pinning Implemented:** `cpu_affinity` is explicitly reported as `not_pinned`; OS thread migration may increase variance in multi-socket/NUMA runs.
4. **Sampled Latency Percentiles:** Latency quantiles are estimated via strided/reservoir sampling (`--latency-stride`, default `64`) rather than recording every operation, avoiding OOM on long runs.
5. **Custom Scan-Heavy Workload E:** `Workload E` (`95% RANGE_SCAN`, `5% INSERT`, length `20`) is a scan-heavy custom profile and not a full YCSB-E reproduction.
6. **Partition-Level Locking & Conservative Arena:** Synchronization and node reclamation operate at partition level (no `DELETE` operation).
