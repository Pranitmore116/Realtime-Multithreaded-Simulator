# Real-Time Multithreaded Simulator & OpalLock-Bench

A dual-layer concurrency engineering repository combining a **C++20 concurrent B+ Tree synchronization benchmark (`OpalLock-Bench`)** with an interactive **Python/Tkinter educational OS multithreading simulator**.

---

## Research Benchmark Showcase: `OpalLock-Bench` ([`opallock_bench/`](opallock_bench/))

Extended from the original Python educational simulator into a native **C++20 benchmark suite** (`opallock_bench/`) to eliminate Python's Global Interpreter Lock (GIL) and measure real multicore lock contention, tail latency (`P50` / `P95` / `P99`), structural modification overhead, and dynamic workload phase-shift adaptation across **1,000,000 keys** in a 16-partition B+ Tree.

### Key Empirical Findings (`threads = 4`, `N = 1,000,000`, `n = 3`, Zipfian $\theta = 0.99`)

- **Eliminates `std::shared_mutex` P99 Tail-Latency Collapse (`workload_a`, 50% GET / 50% UPDATE):** Under 4-thread Zipfian contention, `std::shared_mutex` stalls to **`18.93 us` P99** (`2.2640 Mops/s`). `OPAL Hybrid + Adaptive` improves throughput by **`~1.62x`** (`3.6783 Mops/s`, **`+62.47%`**) and cuts P99 tail latency by **`84.68%`** (`2.90 us`), while `OPAL-Inspired Hybrid` cuts P99 by **`90.32%`** (`1.83 us`, `3.5838 Mops/s`).
- **Tightest Throughput Stability Across Repetitions:** `OPAL Hybrid + Adaptive` achieves **`3.30%` CV** (`std = 0.1215 Mops/s`) on 4-thread `workload_a`, far tighter than `MCS Queue Lock` (`18.57%` CV) and `Optimistic Versioned` (`23.19%` CV).
- **Resilient on Read-Mostly (`workload_b`) & Scan+Insert (`workload_e`) Workloads:** Exclusive FIFO queuing causes `MCS Queue Lock` to collapse to `0.2502 Mops/s` (`193.30 us` P99) on `workload_b` and `0.0582 Mops/s` (`1370.73 us` P99) on `workload_e`. `OPAL-Inspired Hybrid` avoids serialization, sustaining `2.7515 Mops/s` on `workload_b` and leading `workload_e` at **`2.2940 Mops/s`** (`+65.02%` over `std::shared_mutex`, `2.43 us` P99).
- **Verified Low-Core Contention Trade-Off:** At narrow 4-thread concurrency on write-heavy 50/50 Zipfian `workload_a`, pure `MCS Queue Lock` still achieves higher peak mean throughput (`4.9743 Mops/s`, `1.33 us` P99) than `OPAL Hybrid + Adaptive` (`3.6783 Mops/s`) due to adaptive-controller monitoring overhead, at the cost of much higher run-to-run variance (`18.57%` CV).

### Research Figures

![Throughput Scalability on Workload A](opallock_bench/results/figures/throughput_scalability.png)

![Tail Latency Comparison on 4-Thread Workload A](opallock_bench/results/figures/tail_latency_comparison.png)

![Phase-Shift Workload Adaptation Over Time](opallock_bench/results/figures/phase_shift_adaptation.png)

### Benchmark Navigation

- **Architecture, Setup & Limitations:** [`opallock_bench/README.md`](opallock_bench/README.md)
- **Full 47-Group Research Report:** [`opallock_bench/results/summary/research_findings.md`](opallock_bench/results/summary/research_findings.md)
- **Statistical Summary CSV:** [`opallock_bench/results/summary/statistical_summary.csv`](opallock_bench/results/summary/statistical_summary.csv)

---

## Original Python Educational Simulator

An interactive Python/Tkinter desktop application for visualizing operating-system thread mapping models and classical synchronization primitives in real time. The original educational simulator remains untouched and independent of `opallock_bench/`.

- **Thread Mapping Models ([`thread_models.py`](thread_models.py)):**
  - **Many-to-One (`ManyToOne`)**: Simulates multiple user-level threads multiplexed onto a single sequential execution flow.
  - **One-to-Many (`OneToMany`)**: Spawns a dedicated Python `threading.Thread` per logical thread (modeled and labeled as `One-to-Many` in the UI).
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
