# OpalLock-Bench Workload Drivers (Reserved for Phase 4)

This directory is reserved for the benchmark execution harnesses to be implemented in later phases:

- YCSB-A (50% `GET`, 50% `UPDATE`)
- YCSB-B (95% `GET`, 5% `UPDATE`)
- YCSB-E (95% `RANGE_SCAN`, 5% `INSERT`, scan lengths 10-50)
- Dynamic phase-shift workload driver (multi-phase workload transitions)
- Thread worker barrier coordination, warm-up/measurement timers, and CSV result emission

In **Phase 1 (Foundation)**, only architectural interfaces, YAML experiment specifications, and foundation validation tests exist. No synthetic or simulated benchmark results are generated here.
