# OpalLock-Bench

**Operation-Aware Hybrid Synchronization Benchmark for Partitioned In-Memory Concurrent B+ Trees**

Inspired by *"Opal: Operation-Aware Hybrid Locking for Modern In-Memory Indexes"* (VLDB 2026, RS3Lab).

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

> **Research Integrity Distinction:** `OpalHybridLock` is an OPAL-inspired C++20 implementation tailored to our partitioned B+ Tree rather than claiming byte-for-byte reproduction of the original VLDB 2026 RS3Lab system. `AdaptivePhaseController` (`AdaptiveExtension`) is explicitly an original project extension and is logged separately from `OpalHybrid`.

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
| **C++20 Compiler & Build** | `GCC 16.2.0` (WinLibs POSIX UCRT), `CMake 4.4.4`, `Ninja 1.13.2` | Verified locally (`Release`, `-std=c++20`) |
| **Python Analysis** | `Python 3.13` (Anaconda) with `matplotlib 3.10.6` | Verified locally (`9/9` unit tests pass) |
| **CPU Affinity** | `not_pinned` | Documented default in `environment_info.cpp` |

---

## 4. Key Quantitative Results & Figures

> [!NOTE]
> **Verified Local Execution (`n=3` repetitions, `1, 2, 4` threads):**
> All `8/8` CTest targets (`OpalLock.FoundationTests` through `OpalLock.CliCorrectnessEquivalence`) and `9/9` Python analysis unit tests pass on this host. Measured results below reflect `9` validated raw CSV files (`167` valid runs, `0` failed runs, `160` phase-shift time-series samples) executed with `warmup = 2s`, `duration = 5s`, `repetitions = 3` (`seed = 42`) across `Workload A`, `Workload B`, `Workload E` (`zipfian`, `theta = 0.99`), and `Phase-Shift` (`2, 4` threads, `warmup = 2s`, `duration = 6s`). Because `n = 3 < 5` and the host has `2` physical / `4` logical cores, `8`/`16`-thread sweeps and full `uniform` sweeps from `config/experiments.yaml` remain unexecuted, and findings are exploratory.

### Exploratory Measured Highlights (`threads = 1, 2, 4`, `n = 3`, Zipfian `theta = 0.99`)

| Workload (`n=3`) | Threads | Lock Mode | Mean (Mops/s) | 95% t-CI (Mops/s) | P99 (us) | vs `pessimistic_rw` Tput |
|---|---:|---|---:|---:|---:|---:|
| **Workload A** (50% GET / 50% UPDATE) | `4` | `mcs_exclusive` | `4.9743` | `[2.679, 7.269]` | `1.33` | `+119.71%` |
| **Workload A** | `4` | `adaptive_extension` | `3.6783` | `[3.376, 3.980]` | `2.90` | `+62.47%` |
| **Workload A** | `4` | `opal_hybrid` | `3.5838` | `[2.773, 4.395]` | `1.83` | `+58.29%` |
| **Workload A** | `4` | `optimistic_version` | `3.4832` | `[1.476, 5.490]` | `3.13` | `+53.85%` |
| **Workload A** | `4` | `pessimistic_rw` | `2.2640` | `[2.055, 2.473]` | `18.93` | `+0.00%` |
| **Workload B** (95% GET / 5% UPDATE) | `4` | `optimistic_version` | `3.3859` | `[0.000, 7.141]` | `1.43` | `+99.92%` |
| **Workload B** | `4` | `opal_hybrid` | `2.7515` | `[0.106, 5.397]` | `1.53` | `+62.46%` |
| **Workload B** | `4` | `adaptive_extension` | `2.3130` | `[0.282, 4.344]` | `1.67` | `+36.56%` |
| **Workload B** | `4` | `pessimistic_rw` | `1.6937` | `[1.349, 2.038]` | `4.80` | `+0.00%` |
| **Workload B** | `4` | `mcs_exclusive` | `0.2502` | `[0.029, 0.471]` | `193.30` | `-85.23%` |
| **Workload E** (95% SCAN / 5% INSERT) | `4` | `opal_hybrid` | `2.2940` | `[0.000, 5.040]` | `2.43` | `+65.02%` |
| **Workload E** | `4` | `optimistic_version` | `1.7558` | `[1.363, 2.148]` | `2.20` | `+26.30%` |
| **Workload E** | `4` | `adaptive_extension` | `1.6076` | `[0.778, 2.437]` | `2.53` | `+15.64%` |
| **Workload E** | `4` | `pessimistic_rw` | `1.3901` | `[1.371, 1.409]` | `5.87` | `+0.00%` |
| **Workload E** | `4` | `mcs_exclusive` | `0.0582` | `[0.020, 0.096]` | `1370.73` | `-95.81%` |
| **Phase-Shift** (`adaptive_extension`) | `2` / `4` | `adaptive_extension` | `2.6792` / `3.7306` | `[2.405, 2.954]` / `[2.824, 4.638]` | `2.17` / `4.77` | `45.33` / `58.33` transitions |

### Statistical Pipeline & Generated Figures

- [`analysis/analyze_results.py`](analysis/analyze_results.py) aggregates strictly over comparable `(is_smoke_test, workload, key_distribution, zipf_theta, thread_count, dataset_size, measurement_seconds, build_type)` contexts, computing mean/median/stdev/CV throughput, exact **95% Student-$t$ confidence intervals** (`t_critical_95`), P50/P95/P99 latencies in microseconds, optimistic abort rates, batch sizes, structural split counts (`smo_total`), adaptive transition counts, and relative improvements against matching `pessimistic_rw` baselines into [`results/summary/research_findings.md`](results/summary/research_findings.md) and `results/summary/statistical_summary.csv`.
- [`analysis/generate_plots.py`](analysis/generate_plots.py) generates three 300 DPI research figures strictly from verified CSV rows:
  1. `results/figures/throughput_scalability.png` — Throughput (Mops/sec) vs thread count across synchronization modes with 95% Student-$t$ error bars.
  2. `results/figures/tail_latency_comparison.png` — P50 / P95 / P99 latency (microseconds) across synchronization modes at comparable high contention.
  3. `results/figures/phase_shift_adaptation.png` — Interval throughput (`Mops/sec`) over elapsed time across Phase 1 -> Phase 2 transition, plotted strictly from `results/logs/*_timeseries.csv` and `results/logs/*_adaptive_transitions.csv`.

See [`results/summary/research_findings.md`](results/summary/research_findings.md) for the complete 59-group statistical breakdown.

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

## 6. Threats to Validity & Future Work

1. **Exploratory Sample Size & Unexecuted Full Matrix:** All `8/8` CTest targets (`OpalLock.FoundationTests` through `OpalLock.CliCorrectnessEquivalence`) and `9/9` Python analysis tests pass locally under `GCC 16.2.0` (`Release`, `-std=c++20`), but ASan/TSan sanitizer runs, `8`/`16`-thread sweeps, and full `5`-repetition `uniform` sweeps from `config/experiments.yaml` remain unexecuted (`n=3` exploratory runs only).
2. **Host Concurrency Ceiling (`2` Physical / `4` Logical Cores):** Full thread sweeps (`8` and `16` threads) on the current host will oversubscribe physical cores. Genuine multicore scalability characterization requires `>= 16` physical cores.
3. **Lack of Thread Pinning & Frequency Lock:** `cpu_affinity` is recorded as `not_pinned` and CPU frequency scaling is uncontrolled on consumer OS environments, introducing scheduling jitter across repetitions.
4. **Sampled Tail Latency:** Latency percentiles (`p50`, `p95`, `p99`, `max`) rely on strided sampling (`--latency-stride 64`) with Algorithm R reservoir fallback rather than tracing every operation, balancing memory overhead against exactness on extreme multi-million-op runs.
5. **Workload Scope & Custom `Workload E`:** Workloads cover synthetic Zipfian/Uniform/Hot-key point and range patterns (`Workload E` uses custom fixed-length scans and inserts); `DELETE` operations and persistent recovery are outside current scope.
6. **Partition-Level Locking & Monotonic Arena Allocation:** Structural locks and optimistic versions guard whole B+ Tree partitions, and index node storage uses monotonic arena ownership (safe without hazard pointers/EBR because `DELETE` is omitted; supporting `DELETE` in future work will require epoch-based memory reclamation).
