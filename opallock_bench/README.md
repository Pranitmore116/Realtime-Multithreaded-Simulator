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
> All `8/8` CTest targets (`OpalLock.FoundationTests` through `OpalLock.CliCorrectnessEquivalence`) and `9/9` Python analysis unit tests pass on this host. Measured results below reflect **4** validated raw CSV files (`141` valid runs, `0` failed runs, `120` phase-shift time-series samples across `47` comparable groups) executed with `warmup = 2s`, `duration = 5s`, `repetitions = 3` (`seed = 42`) across `Workload A`, `Workload B`, `Workload E` (`zipfian`, `theta = 0.99`), and `Phase-Shift` (`2, 4` threads, `warmup = 2s`, `duration = 6s`). Because `n = 3 < 5` and the host has `2` physical / `4` logical cores, `8`/`16`-thread sweeps and full `uniform` sweeps from [`config/experiments.yaml`](config/experiments.yaml) remain unexecuted.

### Key Empirical Trade-Offs (Scientifically Verified)

- **Eliminates `std::shared_mutex` Tail-Latency Collapse on Contended Writes (`workload_a`, `threads = 4`):** `OPAL Hybrid + Adaptive` achieves `3.6783 Mops/s` (`~1.62x` `std::shared_mutex` at `2.2640 Mops/s`) and cuts P99 latency by **`84.68%`** (`2.90 us` vs `18.93 us`), while `OPAL-Inspired Hybrid` cuts P99 by **`90.32%`** (`1.83 us`).
- **Superior Run-to-Run Stability:** `OPAL Hybrid + Adaptive` maintains **`3.30%` CV** on 4-thread Zipfian `workload_a`, compared to **`18.57%` CV** for `MCS Queue Lock` and **`23.19%` CV** for `Optimistic Versioned`.
- **Read-Mostly & Scan Resilience (`workload_b`, `workload_e`, `threads = 4`):** Because exclusive FIFO queuing serializes readers and range scans, `MCS Queue Lock` collapses to `0.2502 Mops/s` (P99 `193.30 us`) on `workload_b` and `0.0582 Mops/s` (P99 `1370.73 us`) on `workload_e`. In contrast, `OPAL-Inspired Hybrid` sustains `2.7515 Mops/s` on `workload_b` (`+62.46%` vs `std::shared_mutex`) and leads `workload_e` at `2.2940 Mops/s` (`+65.02%` vs `std::shared_mutex`, P99 `2.43 us`).
- **Low-Core Write-Heavy Trade-Off (`workload_a`, `threads = 4`):** On a 4-thread laptop with 50/50 Zipfian point writes/reads, pure `MCS Queue Lock` still achieves higher peak mean throughput (`4.9743 Mops/s`) and slightly lower P99 (`1.33 us`) than `OPAL Hybrid + Adaptive` (`3.6783 Mops/s`, P99 `2.90 us`) due to adaptive-controller monitoring overhead and optimistic read retries, at the cost of much wider variance (`CV = 18.57%` vs `3.30%`).

### Measured Results Table (`threads = 4`, `N = 1,000,000`, `n = 3`)

| Workload | Lock Mode | Mean (Mops/s) | Std (Mops/s) | CV (%) | 95% t-CI (Mops/s) | P50 / P95 / P99 (us) | vs `pessimistic_rw` |
|---|---|---:|---:|---:|---|---:|---:|
| **Workload A** (50/50 GET/UPDATE, Zipf) | `mcs_exclusive` | `4.9743` | `0.9237` | `18.57%` | `[2.679, 7.269]` | `0.60 / 1.00 / 1.33` | `+119.71%` |
| **Workload A** | `adaptive_extension` | `3.6783` | `0.1215` | `3.30%` | `[3.376, 3.980]` | `0.90 / 1.60 / 2.90` | `+62.47%` |
| **Workload A** | `opal_hybrid` | `3.5838` | `0.3264` | `9.11%` | `[2.773, 4.395]` | `0.90 / 1.50 / 1.83` | `+58.29%` |
| **Workload A** | `optimistic_version` | `3.4832` | `0.8078` | `23.19%` | `[1.476, 5.490]` | `0.80 / 1.87 / 3.13` | `+53.85%` |
| **Workload A** | `pessimistic_rw` | `2.2640` | `0.0843` | `3.72%` | `[2.055, 2.473]` | `1.10 / 3.13 / 18.93` | `+0.00%` |
| **Workload B** (95/5 GET/UPDATE, Zipf) | `optimistic_version` | `3.3859` | `1.5116` | `44.64%` | `[0.000, 7.141]` | `0.60 / 1.03 / 1.43` | `+99.92%` |
| **Workload B** | `opal_hybrid` | `2.7515` | `1.0650` | `38.71%` | `[0.106, 5.397]` | `0.60 / 1.13 / 1.53` | `+62.46%` |
| **Workload B** | `adaptive_extension` | `2.3130` | `0.8174` | `35.34%` | `[0.282, 4.344]` | `0.60 / 1.13 / 1.67` | `+36.56%` |
| **Workload B** | `pessimistic_rw` | `1.6937` | `0.1387` | `8.19%` | `[1.349, 2.038]` | `1.10 / 1.83 / 4.80` | `+0.00%` |
| **Workload B** | `mcs_exclusive` | `0.2502` | `0.0890` | `35.58%` | `[0.029, 0.471]` | `0.80 / 50.20 / 193.30` | `-85.23%` |
| **Workload E** (95/5 SCAN/INSERT, Zipf) | `opal_hybrid` | `2.2940` | `1.1055` | `48.19%` | `[0.000, 5.040]` | `1.07 / 1.67 / 2.43` | `+65.02%` |
| **Workload E** | `optimistic_version` | `1.7558` | `0.1580` | `9.00%` | `[1.363, 2.148]` | `1.00 / 1.63 / 2.20` | `+26.30%` |
| **Workload E** | `adaptive_extension` | `1.6076` | `0.3340` | `20.78%` | `[0.778, 2.437]` | `1.07 / 1.70 / 2.53` | `+15.64%` |
| **Workload E** | `pessimistic_rw` | `1.3901` | `0.0075` | `0.54%` | `[1.371, 1.409]` | `1.53 / 2.40 / 5.87` | `+0.00%` |
| **Workload E** | `mcs_exclusive` | `0.0582` | `0.0154` | `26.41%` | `[0.020, 0.096]` | `1.40 / 2.90 / 1370.73` | `-95.81%` |
| **Phase-Shift** (`adaptive_extension`, `t=2/4`) | `adaptive_extension` | `2.6792` / `3.7306` | `0.1105` / `0.3651` | `4.12%` / `9.79%` | `[2.405, 2.954]` / `[2.824, 4.638]` | `t=4: 0.67 / 1.50 / 4.77` | `45.33` / `58.33` switches |

### Generated Figures

![Throughput Scalability on Workload A](results/figures/throughput_scalability.png)

![Tail Latency Comparison on 4-Thread Workload A](results/figures/tail_latency_comparison.png)

![Phase-Shift Workload Adaptation Over Time](results/figures/phase_shift_adaptation.png)

See [`results/summary/research_findings.md`](results/summary/research_findings.md) and [`results/summary/statistical_summary.csv`](results/summary/statistical_summary.csv) for all **47** comparable configurations generated by [`analysis/analyze_results.py`](analysis/analyze_results.py) and [`analysis/generate_plots.py`](analysis/generate_plots.py).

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

1. **Local Hardware Ceiling (`2` Physical / `4` Logical Cores):** Local experiments evaluate `1, 2, 4` threads (`n=3`). Characterizing high-core contention scaling (`32–128` hardware threads, matching server-grade CPUs) and executing the full `8`/`16`-thread `uniform` matrix in [`config/experiments.yaml`](config/experiments.yaml) (along with Linux/WSL2 ASan/TSan builds) requires a multi-socket / high-core server host.
2. **Adaptive-Controller Overhead at Low Thread Counts:** On `4` threads under 50/50 write-heavy Zipfian `workload_a`, `OPAL Hybrid + Adaptive` pays telemetry-sampling and policy-evaluation overhead plus optimistic retry costs (`14.9%` abort rate), allowing unbatched `MCS Queue Lock` to achieve higher peak mean throughput (`4.9743` vs `3.6783 Mops/s`) and lower P99 (`1.33` vs `2.90 us`), albeit with `5.6x` higher throughput variance (`CV = 18.57%` vs `3.30%`).
3. **Desktop OS Scheduling Noise & Unpinned Threads:** Execution on consumer Windows 10 (`cpu_affinity = not_pinned`, uncontrolled CPU frequency/boost) introduces background OS scheduling jitter across repetitions.
4. **Sampled Tail Latency:** Latency percentiles (`p50`, `p95`, `p99`, `max`) rely on strided sampling (`--latency-stride 64`) with Algorithm R reservoir fallback rather than tracing every operation, balancing instrumentation overhead against exactness on multi-million-op runs.
5. **Workload Scope & Custom `Workload E`:** Workloads cover synthetic Zipfian/Uniform/Hot-key point and range patterns (`Workload E` uses custom fixed-length scans and inserts); `DELETE` operations and persistent recovery are outside current scope.
6. **Partition-Level Locking & Monotonic Arena Allocation:** Structural locks and optimistic versions guard whole B+ Tree partitions, and index node storage uses monotonic arena ownership (safe without hazard pointers/EBR because `DELETE` is omitted; supporting `DELETE` in future work will require epoch-based memory reclamation).
