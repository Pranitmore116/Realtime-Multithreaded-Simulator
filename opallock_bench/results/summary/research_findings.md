# OpalLock-Bench Research Findings

> **Status: PENDING EXPERIMENTAL DATA (0 Valid Benchmark Runs Executed Locally).**

No validated benchmark CSV rows exist under `opallock_bench/results/raw/` yet. Per project research integrity rules, zero synthetic measurements, confidence intervals, or performance claims have been generated.

## Summary of Experimental Readiness

- **Raw CSV files inspected:** 0
- **Valid completed runs:** 0
- **Failed/incomplete runs:** 0
- **Phase-shift time-series points:** 0

## Planned Analysis Topics (Awaiting Real Execution Logs)

Once CMake + a C++20 compiler execute `run_all.sh` (or `run_all.ps1`), `analyze_results.py` will populate each section strictly from validated measurements:

1. **Throughput scalability:** Pending multi-thread sweep (`1, 2, 4, 8, 16`) with 95% Student-$t$ CIs.
2. **Read-heavy workload behavior (`Workload B`, 95% GET / 5% UPDATE):** Pending.
3. **Update-heavy workload behavior (`Workload A`, 50% GET / 50% UPDATE):** Pending.
4. **Scan-heavy workload behavior (`Workload E`, custom 95% RANGE_SCAN / 5% INSERT):** Pending.
5. **Tail latency (`P50`, `P95`, `P99` in microseconds):** Pending.
6. **MCS locking behavior:** Pending exclusive queue contention and wait telemetry.
7. **Optimistic read success and abort behavior:** Pending abort-rate and fallback counts.
8. **Update batching effectiveness (`UpdateBatcher`):** Pending average/max batch sizes and queue wait.
9. **Structural modification overhead (`leaf_splits`, `internal_splits`, `root_splits`):** Pending.
10. **Adaptive phase-controller behavior (`AdaptivePhaseController`):** Pending state transition & dwell-time telemetry.
