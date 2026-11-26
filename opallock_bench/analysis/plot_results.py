#!/usr/bin/env python3
"""OpalLock-Bench Result Analysis & Plotting Pipeline (Phase 1 Foundation).

This script will eventually generate three publication-style figures from real
benchmark CSV measurements logged under `results/*.csv`:
  1. Throughput scalability across thread counts (1, 2, 4, 8, 16)
  2. Tail latency (p50/p95/p99) under skewed vs. uniform contention
  3. Dynamic phase-shift workload behavior over time

Rule 2 (Real Measurements Only):
This script strictly refuses to fabricate, simulate, or hardcode benchmark
numbers. In Phase 1, when no measurement CSVs exist, it reports pending status
and exits cleanly without generating placeholder plots.
"""

from __future__ import annotations

import argparse
import csv
from pathlib import Path
import sys

REQUIRED_CSV_COLUMNS = (
    "experiment_name",
    "workload_name",
    "lock_mode",
    "lock_provenance",
    "distribution",
    "zipf_theta",
    "thread_count",
    "repetition_index",
    "total_operations",
    "elapsed_seconds",
    "throughput_ops_per_sec",
    "p99_ns",
    "valid_measurement",
)


def validate_csv_file(csv_path: Path) -> int:
    """Validate that a results CSV conforms to the benchmark schema and has real rows."""
    with csv_path.open("r", encoding="utf-8", newline="") as handle:
        reader = csv.DictReader(handle)
        if reader.fieldnames is None:
            raise ValueError(f"{csv_path}: CSV file is empty")
        missing = [col for col in REQUIRED_CSV_COLUMNS if col not in reader.fieldnames]
        if missing:
            raise ValueError(f"{csv_path}: missing required columns: {', '.join(missing)}")

        row_count = 0
        for idx, row in enumerate(reader, start=2):
            if row.get("valid_measurement") != "1":
                raise ValueError(
                    f"{csv_path}:{idx}: contains unverified row (valid_measurement != 1)"
                )
            row_count += 1
        return row_count


def main() -> int:
    default_root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(
        description="OpalLock-Bench CSV validator and plotting script (Phase 1 foundation)."
    )
    parser.add_argument(
        "--results-dir",
        type=Path,
        default=default_root / "results",
        help="Directory containing measured CSV outputs.",
    )
    parser.add_argument(
        "--figures-dir",
        type=Path,
        default=default_root / "figures",
        help="Output directory for generated figures.",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Validate existing CSV files (or confirm pending Phase 1 state) without plotting.",
    )
    args = parser.parse_args()

    csv_files = sorted(args.results_dir.glob("*.csv")) if args.results_dir.exists() else []
    if not csv_files:
        print(
            f"[OpalLock-Bench] No measurement CSV files found in {args.results_dir}. "
            "Benchmark measurements are pending Phases 4-5; no placeholder figures generated."
        )
        return 0

    total_rows = 0
    for csv_path in csv_files:
        try:
            count = validate_csv_file(csv_path)
            total_rows += count
            print(f"[OpalLock-Bench] Validated {csv_path.name}: {count} measured row(s).")
        except ValueError as exc:
            print(f"[OpalLock-Bench] Schema error: {exc}", file=sys.stderr)
            return 1

    if args.check:
        print(f"[OpalLock-Bench] CSV schema check passed ({total_rows} total measured rows).")
        return 0

    # Lazy import so --check works in minimal Python environments without matplotlib.
    try:
        import matplotlib  # noqa: F401
    except ImportError:
        print(
            "[OpalLock-Bench] matplotlib is not installed; skipping plot rendering.",
            file=sys.stderr,
        )
        return 1

    # TODO(Phase 5): Implement figure generation for the three benchmark plots in args.figures_dir.
    print("[OpalLock-Bench] Plot rendering is scheduled for Phase 5.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
