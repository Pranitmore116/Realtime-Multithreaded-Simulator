# Real-Time Multithreaded Simulator & OpalLock-Bench

## OpalLock-Bench (C++20 Concurrent B+ Tree Synchronization Benchmark)

[`opallock_bench/`](opallock_bench/) extends this repository from its original Python educational simulator into a standalone **C++20 concurrent index synchronization benchmark** built to eliminate Python's GIL and evaluate five lock designs (`pessimistic_rw`, `optimistic_version`, `mcs_exclusive`, `opal_hybrid`, and `adaptive_extension`) across **1,000,000 keys** with **95% Student-$t$ confidence intervals** (`250` validated runs, `0` failed runs across `50` configurations; see [`opallock_bench/README.md`](opallock_bench/README.md)).

### Key Verified Findings (`n = 5`, `250` valid runs, `0` failures, `1,000,000` keys, `t = 4`)

- **Phase-Shift (`95/5` read -> `10/90` hot-region write):** `OPAL-Inspired Hybrid` leads all 5 mechanisms at `5.0145 Mops/s` (`+173.40%` vs `std::shared_mutex`, `CV = 1.50%`), cuts P99 tail latency by `95.61%` (`1.60 us` vs `36.44 us`) as combiner batching scales to `2.36` updates/batch, and `AdaptiveExtension` converges cleanly in `2.00` switches.
- **Scan + Insert (`Workload E`, `89,239` B+ Tree splits):** `OPAL-Inspired Hybrid` leads at `3.7215 Mops/s` (`+61.36%` vs `std::shared_mutex`, `CV = 0.57%`, P99 `2.00 us`).
- **Contended Point Workloads (`Workload A` & `B`, Zipf `theta = 0.99`):** `OPAL-Inspired Hybrid` reaches `4.0700 Mops/s` (`+83.86%`, `-91.12%` P99 at `1.80 us` vs `20.28 us`) on `Workload A` and `7.1532 Mops/s` (`+165.40%`, `CV = 1.22%`) on `Workload B`.

![Throughput Scalability on Workload A](opallock_bench/results/figures/throughput_scalability.png)

![Tail Latency Comparison on 4-Thread Workload A](opallock_bench/results/figures/tail_latency_comparison.png)

![Phase-Shift Workload Adaptation Over Time](opallock_bench/results/figures/phase_shift_adaptation.png)

- **Full Benchmark Guide & Architecture:** [`opallock_bench/README.md`](opallock_bench/README.md)
- **Full 50-Group Statistical Findings:** [`opallock_bench/results/summary/research_findings.md`](opallock_bench/results/summary/research_findings.md)
- **Raw Summary CSV (`n = 5`):** [`opallock_bench/results/summary/statistical_summary.csv`](opallock_bench/results/summary/statistical_summary.csv)

---

## Original Python Educational Simulator

An interactive Python/Tkinter desktop application for visualizing operating-system thread mapping models and classical synchronization primitives in real time. The original educational simulator files ([`main.py`](main.py), [`thread_models.py`](thread_models.py), [`synchronization.py`](synchronization.py), [`visualizer.py`](visualizer.py)) remain untouched and independent of `opallock_bench/`.

- **Thread Mapping Models ([`thread_models.py`](thread_models.py)):**
  - **Many-to-One (`ManyToOne`)**: Simulates multiple user-level threads multiplexed onto a single sequential execution flow.
  - **One-to-Many (`OneToMany`)**: Spawns a dedicated Python `threading.Thread` per logical thread (labeled `One-to-Many` in the UI).
  - **Many-to-Many (`ManyToMany`)**: Maps multiple logical threads across a bounded pool of 3 concurrent execution slots gated by `threading.Semaphore(3)`.
- **Thread State Lifecycle ([`visualizer.py`](visualizer.py)):** Thread-safe Tkinter Canvas visualization displaying `READY` (yellow), `RUNNING` (green with pulsing glow), `WAITING` (blue), and `TERMINATED` (red) states.
- **Synchronization Demonstrations ([`synchronization.py`](synchronization.py)):**
  - **Binary Semaphore Demo (`SemaphoreDemo`)**: Illustrates mutual exclusion across 4 threads using `threading.Semaphore(1)`.
  - **Producer–Consumer Monitor Demo (`MonitorDemo`)**: Demonstrates condition-variable coordination using `threading.Lock()` and `threading.Condition`.
- **Live Event Logging ([`main.py`](main.py)):** Displays thread state transitions and critical-section events in a live GUI log window.

### Running the Educational Simulator

Requires Python 3.10+ with standard-library `tkinter`:

```bash
python main.py
```
