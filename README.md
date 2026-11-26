# Real-Time Multi-threaded Application Simulator

An interactive Python/Tkinter desktop application for visualizing operating-system thread mapping models and classical synchronization primitives in real time.

## Educational Simulator Features

- **Thread Mapping Models (`thread_models.py`):**
  - **Many-to-One (`ManyToOne`)**: Simulates multiple user-level threads multiplexed onto a single sequential execution flow.
  - **One-to-Many (`OneToMany`)**: Spawns a dedicated Python `threading.Thread` per logical thread (modeled and labeled as `One-to-Many` in the UI).
  - **Many-to-Many (`ManyToMany`)**: Maps multiple logical threads across a bounded pool of 3 concurrent execution slots gated by `threading.Semaphore(3)`.
- **Thread State Lifecycle (`visualizer.py`):** Real-time Tkinter Canvas visualization displaying `READY` (yellow), `RUNNING` (green with pulsing glow), `WAITING` (blue), and `TERMINATED` (red) states.
- **Synchronization Demonstrations (`synchronization.py`):**
  - **Binary Semaphore Demo (`SemaphoreDemo`)**: Illustrates mutual exclusion across 4 threads using `threading.Semaphore(1)`.
  - **Producer–Consumer Monitor Demo (`MonitorDemo`)**: Demonstrates condition-variable coordination using `threading.Lock()` and `threading.Condition`.
- **Live Event Logging (`main.py`):** Displays timestamped-order thread state transitions and critical-section events in the GUI log window.

### Running the Educational Simulator

Requires Python 3.10+ with standard-library `tkinter`:

```bash
python main.py
```

---

## OpalLock-Bench (Independent C++20 Research Module)

This repository also houses **OpalLock-Bench** in the completely independent [`opallock_bench/`](opallock_bench/) directory:

- **Independent C++20 Research Benchmark:** Evaluates operation-aware hybrid synchronization in concurrent in-memory indexes, inspired by *"Opal: Operation-Aware Hybrid Locking for Modern In-Memory Indexes"* (VLDB 2026, RS3Lab).
- **Zero Replacement / Zero Coupling:** OpalLock-Bench does **not** replace, wrap, or modify the Python/Tkinter educational simulator; both modules operate independently.
- **Separate Build, Tests, Configuration, and Documentation:** Uses its own standalone CMake C++20 build system, CLI binary, CTest foundation suite, YAML experiment specifications, and analysis scripts.

See [`opallock_bench/README.md`](opallock_bench/README.md) for the research motivation, system architecture, hardware specs, and independent build/test instructions.
