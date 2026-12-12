# OpalLock-Bench

**Operation-Aware Hybrid Synchronization Benchmark for Partitioned In-Memory Concurrent B+ Trees**

Inspired by *"Opal: Operation-Aware Hybrid Locking for Modern In-Memory Indexes"* (VLDB 2026).

> [!IMPORTANT]
> **Preservation Notice:** The original Python/Tkinter educational multithreading simulator in the repository root ([`../README.md`](../README.md), [`../main.py`](../main.py), [`../thread_models.py`](../thread_models.py), [`../synchronization.py`](../synchronization.py), [`../visualizer.py`](../visualizer.py)) remains completely untouched and independent. `OpalLock-Bench` is isolated exclusively inside `opallock_bench/`.

---

## 1. Research Motivation

Concurrent in-memory ordered indexes experience divergent contention bottlenecks across read-mostly lookups, point updates, sequential range scans, structural modifications (`INSERT`-driven node splits), and dynamic workload phase transitions:

- **Pessimistic Reader-Writer Locking (`PessimisticRW` / `RwLock`):** Uses `std::shared_mutex` per index partition. Although logical reads share the mutex, every shared acquisition writes to lock metadata and incurs cache-line coherence ping-pong under high read concurrency.
- **Optimistic Versioned Locking (`OptimisticVersion` / `VersionedLock`):** Validates lock-free optimistic read critical sections using atomic sequence versions and `std::atomic` node payloads with bounded retries and explicit `FallbackReadGuard` (`std::shared_mutex`) fallback, eliminating C++20 seqlock undefined behavior while paying retry/fallback penalties under skewed updates.
- **MCS Queue Locking (`McsExclusive` / `McsLock`):** Implements Mellor-Crummey & Scott FIFO local-spinning queues over caller-owned `McsQNode` structures. Because `McsLock` is strictly exclusive, point reads do not share critical sections, trading read concurrency for predictable FIFO handoff under write contention.
- **OPAL-Inspired Operation-Aware Hybrid Synchronization (`OpalHybrid` / `OpalHybridLock`):** Separates synchronization mechanisms by operation semantics:
  1. Optimistic version validation (`GET`, `RANGE_SCAN`) avoiding shared-state stores on the read common path.
  2. Function-pointer-based lock-free update batching (`UpdateBatcher`, bounded Vyukov-style MPSC ring + combiner commit) for `UPDATE` operations.
  3. Exclusive `McsLock` queue acquisition (`SmoGuard`) reserved for structural modifications (leaf/internal/root splits during `INSERT`), while non-splitting `INSERT`s acquire a lightweight `NonSmoWriteGuard` without entering the MCS queue.
- **Original Project Extension (`AdaptiveExtension` / `AdaptivePhaseController`):** An independent extension (disabled by default in `OpalHybrid`, enabled via `--lock adaptive` or `--adaptive true`) that adapts batching threshold, optimistic retry limits, and backpressure across `LOW_CONTENTION`, `MODERATE_CONTENTION`, and `HIGH_CONTENTION` regimes using hysteresis and cooldown timers without altering synchronization safety guarantees.

> **Research Integrity Distinction:** `OpalHybridLock` is an OPAL-inspired C++20 implementation tailored to our partitioned B+ Tree rather than claiming byte-for-byte reproduction of the original VLDB 2026 Opal system. `AdaptivePhaseController` (`AdaptiveExtension`) is explicitly an original project extension and is logged separately from `OpalHybrid`.

---

## 2. System Architecture

`OpalLock-Bench` decouples workload generation, concurrent index synchronization baselines, low-overhead instrumentation, offline statistical validation, and publication-quality plotting inside a standalone CMake C++20 + Python analysis architecture:

```mermaid
flowchart TD
    RootSim["Root Educational Simulator (main.py, thread_models.py, synchronization.py, visualizer.py) - Untouched"]
    Config["CLI (src/main.cpp) & YAML Config (config/experiments.yaml)"]
    EnvInfo["EnvironmentMetadata (environment_info.cpp)"]
    Runner["BenchmarkRunner (benchmark_runner.cpp)"]
    Validator["CorrectnessValidator (std::map Reference & Invariants)"]
    KeyGen["KeyGenerator (Uniform / Gray+Feistel Zipfian / Hot-Region)"]
    Workload["WorkloadDriver (A, B, Custom E, PhaseShift)"]
    Tree["PartitionedBPlusTree (16 Partitions, Leaf/Internal Capacity 64)"]

    Rw["RwLock (PessimisticRW)"]
    Opt["VersionedLock (OptimisticVersion)"]
    Mcs["McsLock (McsExclusive)"]
    Opal["OpalHybridLock (OpalHybrid + UpdateBatcher)"]
    Adaptive["AdaptivePhaseController (AdaptiveExtension)"]

    RawOut["results/raw/<run_id>_raw.csv & results/logs/<run_id>_timeseries.csv"]
    Analysis["Python Analysis Pipeline (validate_results.py -> statistics.py -> analyze_results.py)"]
    SummaryOut["results/summary/statistical_summary.csv & results/summary/research_findings.md"]
    Plots["generate_plots.py -> results/figures/*.png"]

    RootSim -. "Independent Directory" .- Config
    Config --> Runner
    EnvInfo --> Runner
    Runner --> Validator
    Runner --> KeyGen
    Runner --> Workload
    Workload --> Tree
    Tree --> Rw
    Tree --> Opt
    Tree --> Mcs
    Tree --> Opal
    Opal -. "Optional (--adaptive true)" .-> Adaptive
    Runner --> RawOut
    RawOut --> Analysis
    Analysis --> SummaryOut
    RawOut --> Plots
    SummaryOut --> Plots
```

### Module Layout (`opallock_bench/`)

- [`CMakeLists.txt`](CMakeLists.txt): Standalone C++20 build (`opallock_common`, `opallock_bench`, 6 test executables, 8 CTest targets, optional `OPALLOCK_ENABLE_ASAN` and `OPALLOCK_ENABLE_TSAN`).
- [`include/`](include/) & [`src/`](src/): Partitioned B+ Tree (`bplus_tree.hpp/.cpp`), synchronization primitives (`locks/`), workload/key generators (`workload/`, `benchmarks/`), per-thread cache-aligned metrics (`metrics/benchmark_metrics.hpp`), and CLI (`src/main.cpp`).
- [`tests/`](tests/): C++ unit/stress suites (`foundation_tests.cpp`, `bptree_tests.cpp`, `sync_tests.cpp`, `concurrent_index_tests.cpp`, `hybrid_sync_tests.cpp`, `benchmark_tests.cpp`) and Python analysis tests ([`tests/test_analysis.py`](tests/test_analysis.py)).
- [`analysis/`](analysis/): Validation ([`validate_results.py`](analysis/validate_results.py)), statistical engine ([`statistics.py`](analysis/statistics.py)), markdown/CSV synthesizer ([`analyze_results.py`](analysis/analyze_results.py)), and Matplotlib figure generator ([`generate_plots.py`](analysis/generate_plots.py)).
- [`run_all.sh`](run_all.sh) & [`run_all.ps1`](run_all.ps1): Cross-platform end-to-end build, CTest, benchmark execution, validation, statistical reporting, and figure generation scripts.

---

## 3. Experimental Setup

### Workloads & Parameters ([`config/experiments.yaml`](config/experiments.yaml))

| Parameter / Profile | Configured Specification | Notes |
|---|---|---|
| **Workload A (`workload_a`)** | `50% GET`, `50% UPDATE` | Update-heavy point access profile |
| **Workload B (`workload_b`)** | `95% GET`, `5% UPDATE` | Read-mostly point access profile |
| **Workload E (`workload_e`)** | `95% RANGE_SCAN` (len `20`), `5% INSERT` | Custom scan-heavy profile (not claimed as full YCSB-E equivalence) |
| **Phase-Shift (`phase_shift`)** | Phase 1: `95% GET / 5% UPDATE` -> Phase 2: `10% GET / 90% UPDATE` | Switches at `phase_switch_fraction = 0.5`; Phase 2 focuses accesses on hot region |
| **Thread Counts** | `1, 2, 4, 8, 16` | Multi-core contention sweep |
| **Key Distributions** | `uniform`, `zipfian` (`theta = 0.99`) | Gray inversion over exact $\zeta(N, \theta)$ wrapped in bijective 4-round Feistel permutation |
| **Index Configuration** | `1,000,000` initial keys, `16` partitions, leaf/internal capacity `64` | Key domain `i * 16` (`key_space_size = 16,000,000`) |
| **Timing & Repetitions** | `warmup = 10s`, `measurement = 30s`, `repetitions = 5`, `seed = 42` | Repetition runs treated as independent experimental units |
| **Latency Sampling** | `--latency-stride 64`, `100,000` max samples/thread | Algorithm R reservoir fallback (reported as sampled estimates) |

### Host Hardware & Toolchain Disclosure

Collected from the local development host (`environment_info.cpp` falls back to `"unknown"` when executed without detectable OS/compiler fields):

| Hardware / Environment Field | Observed Development Host Value | Status / Notes |
|---|---|---|
| **OS / Platform** | `Windows 10 Home Single Language build 26200 (x86_64)` | Detected locally |
| **CPU Model** | `Intel(R) Core(TM) i3-1005G1 CPU @ 1.20GHz` | Detected locally |
| **Physical / Logical Cores** | `2` physical cores / `4` logical processors | Detected locally |
| **Total System RAM** | `7959 MiB` (`7.77 GiB`) | Detected locally |
| **CPU Frequency / Governor** | `1.20 GHz` base (unpinned) | Not frequency-locked on Windows host |
| **NUMA Topology** | Single-socket laptop package | `2` physical cores |
| **C++20 Compiler & Build** | `GCC 16.2.0` (WinLibs POSIX UCRT), `CMake 4.4.4`, `Ninja 1.13.2` | Verified locally (`Release`, `-O3 -DNDEBUG -Wall -Wextra -Wpedantic`, `-std=c++20`) |
| **Python Analysis** | `Python 3.13` (Anaconda) with `matplotlib 3.10.6` | Verified locally (`9/9` unit tests pass) |
| **CPU Affinity** | `not_pinned` | Documented default in `environment_info.cpp` |

---

## 4. Key Quantitative Results & Figures

> [!NOTE]
> **Verified Local Execution (`n=5` repetitions, `1, 2, 4` threads):**
> All `8/8` CTest targets (`OpalLock.FoundationTests` through `OpalLock.CliCorrectnessEquivalence`) and `9/9` Python analysis unit tests pass on this host. Measured results below reflect **4** validated raw CSV files (`250` valid runs, `0` failed runs, `500` phase-shift time-series samples across **50** comparable groups) executed with `dataset_size = 1,000,000`, `warmup = 1s`, `duration = 3s` (`repetitions = 5`, `seed = 42`) across `Workload A`, `Workload B`, and `Workload E` (`zipfian`, `theta = 0.99`, threads `1, 2, 4`), plus `Phase-Shift` across all 5 lock modes (`threads = 4`, `warmup = 1s`, `duration = 6s`, `repetitions = 5`, `uniform` Phase 1 transitioning into hot-region writes in Phase 2). Full 8/16-thread and pure-uniform sweeps from [`config/experiments.yaml`](config/experiments.yaml) remain unexecuted on this `2`-core/`4`-thread laptop.

### Key Empirical Findings & Trade-Offs (`t = 4`, `n = 5`, Verified)

- **Top Aggregate Throughput Under Phase-Shift & Scan Contention (`opal_hybrid`):** On 4-thread `Phase-Shift`, `OPAL-Inspired Hybrid` leads all 5 mechanisms at **`5.0145 Mops/s`** (`+173.40%` vs `std::shared_mutex`, `CV = 1.50%`, P99 `1.60 us`), cutting `std::shared_mutex` P99 tail latency (`36.44 us`) by **`95.61%`** and avoiding the Phase 2 collapse suffered by `Optimistic Versioned` (`17.70 us` P99 when readers fall back to `shared_mutex`). On scan+insert `Workload E`, `opal_hybrid` also leads at **`3.7215 Mops/s`** (`+61.36%` vs `std::shared_mutex`, `CV = 0.57%`, P99 `2.00 us`).
- **Update Batching Scales With Partition Collision (`mean_avg_batch_size`):** Across 16 Zipf-permuted partitions on `Workload A` (`t = 4`), updates rarely queue behind one another in the same partition ring (`mean_avg_batch_size = 1.06` updates/batch for both `opal_hybrid` and `adaptive_extension`). Once `Phase-Shift` concentrates 90% hot-region writes onto a single partition in Phase 2, combiner batching engages (**`2.36` updates/batch** on `opal_hybrid`, **`2.25` updates/batch** on `adaptive_extension`), amortizing exclusive `data_gate_` acquisitions and propelling `opal_hybrid` ahead of `mcs_exclusive` (`5.0145` vs `4.9792 Mops/s`).
- **Eliminates `std::shared_mutex` Tail-Latency Collapse on `Workload A`:** On 4-thread Zipfian `Workload A`, `std::shared_mutex` degrades to `20.28 us` P99 (`2.2137 Mops/s`). Both `OPAL-Inspired Hybrid` (`4.0700 Mops/s`, `+83.86%`, P99 `1.80 us`, `-91.12%` P99) and `Optimistic Versioned` (`4.1462 Mops/s`, P99 `3.08 us`) avoid this collapse, while on read-mostly `Workload B`, `Optimistic Versioned` (`7.2204 Mops/s`) and `OPAL-Inspired Hybrid` (`7.1532 Mops/s`, `CV = 1.22%`) sustain `~2.65x`–`2.68x` the throughput of `std::shared_mutex` (`2.6953 Mops/s`).
- **Preemption Convoying & Low-Core Write Trade-Off (`mcs_exclusive` vs `OPAL`):** Under 50/50 point access on 4 threads (`Workload A`), pure `MCS Queue Lock` achieves the highest mean throughput (`5.5177 Mops/s`, P99 `1.32 us`) because cross-partition Zipf writes only form small `1.06`-op batches in `OPAL` while optimistic reads still pay `17.97%` aborts and `OPAL Hybrid + Adaptive` incurs periodic EMA controller evaluation overhead (`3.8375 Mops/s`, `10.00` transitions). Conversely, whenever `MCS Queue Lock` must queue read/scan threads behind exclusive locks on a `2`-physical-core host (`Workload B`: `5.2986 Mops/s`; `Workload E`: `2.5875 Mops/s` vs `3.7215 Mops/s` for `opal_hybrid`), user-space spinlock preemption convoying (amplified by longer cross-partition scan critical sections in `Workload E`) limits its scalability relative to optimistic readers.
- **Stable Phase-Controller Convergence (`AdaptiveExtension`):** With `cooldown_ms = 250`, `evaluation_interval_ops = 16384`, minimum observation sample floors, and `alpha = 0.35` EMA smoothing, `AdaptiveExtension` records **`0.00`** spurious transitions across all read-mostly `Workload B` and `1–2`-thread `Workload E` runs, and converges cleanly in **`2.00`** transitions on `Phase-Shift` (`4.4477 Mops/s`, `CV = 1.43%`).

### Measured Results Table (`threads = 4`, `N = 1,000,000`, `n = 5`, 95% Student-$t$ CI)

| Workload (`n=5`) | Lock Mode | Mean (Mops/s) | Std (Mops/s) | CV (%) | 95% t-CI (Mops/s) | P50 / P95 / P99 (us) | vs `pessimistic_rw` | Extra Telemetry |
|---|---|---:|---:|---:|---|---:|---:|---|
| **Workload A** (50/50 GET/UPDATE, Zipf) | `mcs_exclusive` | `5.5177` | `0.0552` | `1.00%` | `[5.449, 5.586]` | `0.60 / 1.00 / 1.32` | `+149.25%` | exclusive FIFO |
| **Workload A** | `optimistic_version` | `4.1462` | `0.0452` | `1.09%` | `[4.090, 4.202]` | `0.80 / 1.90 / 3.08` | `+87.30%` | `22.00%` aborts |
| **Workload A** | `opal_hybrid` | `4.0700` | `0.1236` | `3.04%` | `[3.917, 4.223]` | `0.90 / 1.50 / 1.80` | `+83.86%` | `1.06` batch, `17.97%` aborts |
| **Workload A** | `adaptive_extension` | `3.8375` | `0.0662` | `1.72%` | `[3.755, 3.920]` | `0.90 / 1.60 / 2.68` | `+73.35%` | `1.06` batch, `10.00` switches |
| **Workload A** | `pessimistic_rw` | `2.2137` | `0.0332` | `1.50%` | `[2.172, 2.255]` | `1.10 / 3.18 / 20.28` | `+0.00%` | baseline |
| **Workload B** (95/5 GET/UPDATE, Zipf) | `optimistic_version` | `7.2204` | `0.1540` | `2.13%` | `[7.029, 7.412]` | `0.50 / 0.92 / 1.18` | `+167.89%` | `3.97%` aborts |
| **Workload B** | `opal_hybrid` | `7.1532` | `0.0874` | `1.22%` | `[7.045, 7.262]` | `0.50 / 1.04 / 1.30` | `+165.40%` | `1.01` batch, `3.23%` aborts |
| **Workload B** | `adaptive_extension` | `6.6727` | `0.3366` | `5.04%` | `[6.255, 7.091]` | `0.60 / 1.02 / 1.32` | `+147.57%` | `0.00` switches |
| **Workload B** | `mcs_exclusive` | `5.2986` | `0.2427` | `4.58%` | `[4.997, 5.600]` | `0.60 / 1.00 / 1.34` | `+96.59%` | exclusive FIFO |
| **Workload B** | `pessimistic_rw` | `2.6953` | `0.2324` | `8.62%` | `[2.407, 2.984]` | `1.18 / 1.88 / 4.28` | `+0.00%` | baseline |
| **Workload E** (95/5 SCAN/INSERT, Zipf) | `opal_hybrid` | `3.7215` | `0.0213` | `0.57%` | `[3.695, 3.748]` | `1.00 / 1.50 / 2.00` | `+61.36%` | `89,239` splits, `1.92%` aborts |
| **Workload E** | `adaptive_extension` | `3.7121` | `0.0310` | `0.84%` | `[3.674, 3.751]` | `1.00 / 1.54 / 2.00` | `+60.95%` | `6.60` switches |
| **Workload E** | `optimistic_version` | `3.5593` | `0.2445` | `6.87%` | `[3.256, 3.863]` | `1.06 / 1.64 / 2.10` | `+54.33%` | `2.55%` aborts |
| **Workload E** | `mcs_exclusive` | `2.5875` | `0.0696` | `2.69%` | `[2.501, 2.674]` | `1.40 / 1.90 / 2.40` | `+12.19%` | spin convoy on scans |
| **Workload E** | `pessimistic_rw` | `2.3064` | `0.0248` | `1.07%` | `[2.276, 2.337]` | `1.50 / 2.24 / 5.00` | `+0.00%` | baseline |
| **Phase-Shift** (`95/5 -> 10/90` hot write) | `opal_hybrid` | `5.0145` | `0.0753` | `1.50%` | `[4.921, 5.108]` | `0.70 / 1.30 / 1.60` | `+173.40%` | `2.36` batch, `8.70%` aborts |
| **Phase-Shift** | `mcs_exclusive` | `4.9792` | `0.0978` | `1.96%` | `[4.858, 5.101]` | `0.70 / 1.04 / 1.40` | `+171.48%` | exclusive FIFO |
| **Phase-Shift** | `adaptive_extension` | `4.4477` | `0.0637` | `1.43%` | `[4.369, 4.527]` | `0.60 / 1.46 / 4.28` | `+142.50%` | `2.25` batch, `2.00` switches |
| **Phase-Shift** | `optimistic_version` | `3.8889` | `0.0582` | `1.50%` | `[3.817, 3.961]` | `0.60 / 1.24 / 17.70` | `+112.03%` | Phase 2 fallback spikes |
| **Phase-Shift** | `pessimistic_rw` | `1.8341` | `0.1442` | `7.86%` | `[1.655, 2.013]` | `1.10 / 3.02 / 36.44` | `+0.00%` | baseline |

### Generated Figures

![Throughput Scalability on Workload A](results/figures/throughput_scalability.png)

![Tail Latency Comparison on 4-Thread Workload A](results/figures/tail_latency_comparison.png)

![Phase-Shift Workload Adaptation Over Time](results/figures/phase_shift_adaptation.png)

See [`results/summary/research_findings.md`](results/summary/research_findings.md) and [`results/summary/statistical_summary.csv`](results/summary/statistical_summary.csv) for all **50** comparable configurations generated by [`analysis/analyze_results.py`](analysis/analyze_results.py) and [`analysis/generate_plots.py`](analysis/generate_plots.py).

---

## 5. Reproducibility Instructions

### Prerequisites

- **C++ Build & Benchmark Execution:** CMake `>= 3.20` and a C++20 compiler (`GCC >= 11`, `Clang >= 14`, or `MSVC 2022`).
- **Python Validation & Statistical Summary:** Python `>= 3.10` (standard library only for [`validate_results.py`](analysis/validate_results.py), [`statistics.py`](analysis/statistics.py), [`analyze_results.py`](analysis/analyze_results.py), and [`tests/test_analysis.py`](tests/test_analysis.py)).
- **Optional Figure Rendering:** `pip install -r opallock_bench/analysis/requirements.txt` (`matplotlib>=3.7`; `numpy`/`pandas` optional).

### Linux / WSL2 One-Command Reproduction

```bash
cd opallock_bench

# Fast smoke benchmark + build + CTest + Python validation, statistics & plots
./run_all.sh

# Full multi-thread, multi-workload experimental suite (config/experiments.yaml)
OPALLOCK_MODE=full ./run_all.sh

# Sanitizer verification runs (GCC / Clang on Linux or WSL2)
OPALLOCK_BUILD_DIR=build-asan OPALLOCK_BUILD_TYPE=RelWithDebInfo OPALLOCK_ENABLE_ASAN=ON ./run_all.sh
OPALLOCK_BUILD_DIR=build-tsan OPALLOCK_BUILD_TYPE=RelWithDebInfo OPALLOCK_ENABLE_TSAN=ON ./run_all.sh

# Re-run Python validation, statistics, and plotting without rebuilding C++
OPALLOCK_ANALYSIS_ONLY=1 ./run_all.sh
```

### Windows PowerShell One-Command Reproduction

```powershell
cd opallock_bench

# Smoke benchmark + build + CTest + Python validation, statistics & plots
.\run_all.ps1 -Mode smoke

# Full configured experimental sweep
.\run_all.ps1 -Mode full

# Python analysis and validation checks only (no C++ compiler required)
.\run_all.ps1 -AnalysisOnly
```

### Standalone Python Verification Commands

```bash
python -B -m unittest opallock_bench/tests/test_analysis.py -v
python -B opallock_bench/analysis/validate_results.py
python -B opallock_bench/analysis/analyze_results.py
python -B opallock_bench/analysis/generate_plots.py --check
```

---

## 6. Limitations & Threats to Validity

1. **Local Hardware Ceiling (`2` Physical / `4` Logical Cores):** Local experiments evaluate `1, 2, 4` threads (`n = 5` repetitions across `Workload A`, `Workload B`, `Workload E`, and `t = 4` `Phase-Shift`). Characterizing high-core contention scaling (`32–128` hardware threads) and running the full `8`/`16`-thread `uniform` sweeps in [`config/experiments.yaml`](config/experiments.yaml) (along with Linux/WSL2 ASan/TSan builds) requires a multi-socket / high-core server host.
2. **Adaptive-Controller Monitoring & Low-Core Write Trade-Off:** Even with `evaluation_interval_ops = 16384` and `cooldown_ms = 250`, periodic `PerThreadMetricsRegistry::snapshot()` mutex collection plus optimistic retry limits (`high_optimistic_max_retries = 2`, `backpressure_spins = 8`) reduce 4-thread throughput vs unthrottled `opal_hybrid` on `Phase-Shift` (`4.4477` vs `5.0145 Mops/s`) and vs `mcs_exclusive` on 50/50 point access `Workload A` (`3.8375` vs `5.5177 Mops/s`).
3. **Desktop OS Scheduling Noise & Preemption Convoying:** Execution on consumer Windows 10 (`cpu_affinity = not_pinned`, uncontrolled CPU frequency/boost) introduces background OS scheduling jitter and user-space spinlock preemption convoying under oversubscribed or long critical sections (most visible on `MCS Queue Lock` during `Workload E` range scans).
4. **Sampled Tail Latency:** Latency percentiles (`p50`, `p95`, `p99`, `max`) rely on strided sampling (`--latency-stride 64`) with Algorithm R reservoir fallback rather than tracing every operation, balancing instrumentation overhead against exactness on multi-million-op runs.
5. **Workload Scope & Custom `Workload E`:** Workloads cover synthetic Zipfian/Uniform/Hot-key point and range patterns (`Workload E` uses custom fixed-length scans and inserts); `DELETE` operations and persistent recovery are outside current scope.
6. **Partition-Level Locking & Monotonic Arena Allocation:** Structural locks and optimistic versions guard whole B+ Tree partitions, and index node storage uses monotonic arena ownership (safe without hazard pointers/EBR because `DELETE` is omitted; supporting `DELETE` in future work will require epoch-based memory reclamation).
