#!/usr/bin/env python3
"""CSV schema and integrity validator for OpalLock-Bench raw and log outputs."""

from __future__ import annotations

import argparse
import csv
from dataclasses import dataclass
from pathlib import Path
import sys
from typing import Dict, List, Optional, Sequence, Tuple

REQUIRED_RAW_COLUMNS: Tuple[str, ...] = (
    "run_id",
    "timestamp_iso8601",
    "is_smoke_test",
    "run_status",
    "failure_reason",
    "lock_mode",
    "lock_provenance",
    "adaptive_enabled",
    "workload",
    "thread_count",
    "dataset_size",
    "key_distribution",
    "zipf_theta",
    "range_scan_length",
    "random_seed",
    "warmup_seconds",
    "target_measurement_seconds",
    "actual_elapsed_seconds",
    "repetition_index",
    "total_operations",
    "throughput_ops_per_sec",
    "throughput_mops",
    "latency_samples",
    "latency_sample_stride",
    "mean_ns",
    "p50_ns",
    "p95_ns",
    "p99_ns",
    "max_ns",
    "read_operations",
    "write_operations",
    "optimistic_attempts",
    "optimistic_successes",
    "optimistic_aborts",
    "optimistic_retries",
    "fallback_count",
    "batches_submitted",
    "batches_processed",
    "batches_formed",
    "avg_batch_size",
    "max_batch_size",
    "queue_wait_avg_ns",
    "mcs_acquisitions",
    "mcs_wait_avg_ns",
    "leaf_splits",
    "internal_splits",
    "root_splits",
    "smo_total",
    "adaptive_transitions",
    "adaptive_time_low_ms",
    "adaptive_time_moderate_ms",
    "adaptive_time_high_ms",
    "compiler",
    "cpp_standard",
    "build_type",
    "optimization_flags",
    "git_commit",
    "cpu_model",
    "physical_cores",
    "logical_cores",
    "total_ram_mib",
    "os_kernel",
    "cpu_affinity",
    "frequency_scaling",
)

REQUIRED_TIMESERIES_COLUMNS: Tuple[str, ...] = (
    "run_id",
    "lock_mode",
    "workload",
    "thread_count",
    "repetition",
    "elapsed_seconds",
    "interval_throughput_ops_sec",
    "interval_throughput_mops",
    "cumulative_operations",
    "phase_label",
    "adaptive_state",
)

NUMERIC_INT_COLS: Tuple[str, ...] = (
    "is_smoke_test",
    "adaptive_enabled",
    "thread_count",
    "dataset_size",
    "range_scan_length",
    "random_seed",
    "repetition_index",
    "total_operations",
    "latency_samples",
    "latency_sample_stride",
    "read_operations",
    "write_operations",
    "optimistic_attempts",
    "optimistic_successes",
    "optimistic_aborts",
    "optimistic_retries",
    "fallback_count",
    "batches_submitted",
    "batches_processed",
    "batches_formed",
    "max_batch_size",
    "mcs_acquisitions",
    "leaf_splits",
    "internal_splits",
    "root_splits",
    "smo_total",
    "adaptive_transitions",
)

NUMERIC_FLOAT_COLS: Tuple[str, ...] = (
    "zipf_theta",
    "warmup_seconds",
    "target_measurement_seconds",
    "actual_elapsed_seconds",
    "throughput_ops_per_sec",
    "throughput_mops",
    "mean_ns",
    "p50_ns",
    "p95_ns",
    "p99_ns",
    "max_ns",
    "avg_batch_size",
    "queue_wait_avg_ns",
    "mcs_wait_avg_ns",
    "adaptive_time_low_ms",
    "adaptive_time_moderate_ms",
    "adaptive_time_high_ms",
)


@dataclass
class ValidatedDataset:
    raw_files: List[Path]
    valid_rows: List[Dict[str, object]]
    failed_rows: List[Dict[str, object]]
    timeseries_rows: List[Dict[str, object]]
    transition_rows: List[Dict[str, str]]
    warnings: List[str]


def _parse_raw_row(raw: Dict[str, str], source: Path, line_no: int) -> Dict[str, object]:
    status = (raw.get("run_status") or "").strip().lower()
    if status not in ("ok", "failed"):
        raise ValueError(f"{source}:{line_no}: invalid run_status '{raw.get('run_status')}'")

    parsed: Dict[str, object] = {k: (v or "").strip() for k, v in raw.items()}
    for col in NUMERIC_INT_COLS:
        try:
            parsed[col] = int(raw[col])
        except (KeyError, ValueError, TypeError) as exc:
            raise ValueError(f"{source}:{line_no}: invalid integer in '{col}': {raw.get(col)!r}") from exc

    for col in NUMERIC_FLOAT_COLS:
        try:
            parsed[col] = float(raw[col])
        except (KeyError, ValueError, TypeError) as exc:
            raise ValueError(f"{source}:{line_no}: invalid float in '{col}': {raw.get(col)!r}") from exc

    if status == "ok":
        if int(parsed["thread_count"]) <= 0 or int(parsed["dataset_size"]) <= 0:
            raise ValueError(f"{source}:{line_no}: ok run has non-positive thread_count or dataset_size")
        if float(parsed["actual_elapsed_seconds"]) <= 0.0:
            raise ValueError(f"{source}:{line_no}: ok run has non-positive actual_elapsed_seconds")
        if float(parsed["throughput_ops_per_sec"]) < 0.0 or float(parsed["p99_ns"]) < 0.0:
            raise ValueError(f"{source}:{line_no}: negative performance metric in ok run")

    return parsed


def load_and_validate_results(results_dir: Path) -> ValidatedDataset:
    """Load and validate all raw CSVs and time-series logs under `results_dir`."""
    raw_dir = results_dir / "raw"
    logs_dir = results_dir / "logs"

    raw_files = sorted(raw_dir.glob("*.csv")) if raw_dir.exists() else []
    valid_rows: List[Dict[str, object]] = []
    failed_rows: List[Dict[str, object]] = []
    warnings: List[str] = []

    for csv_path in raw_files:
        with csv_path.open("r", encoding="utf-8", newline="") as handle:
            reader = csv.DictReader(handle)
            if reader.fieldnames is None:
                raise ValueError(f"{csv_path}: CSV file is empty")
            missing = [col for col in REQUIRED_RAW_COLUMNS if col not in reader.fieldnames]
            if missing:
                raise ValueError(f"{csv_path}: missing required columns: {', '.join(missing)}")

            file_rows = 0
            for idx, row in enumerate(reader, start=2):
                parsed = _parse_raw_row(row, csv_path, idx)
                file_rows += 1
                if parsed["run_status"] == "ok":
                    valid_rows.append(parsed)
                else:
                    failed_rows.append(parsed)
            if file_rows == 0:
                warnings.append(f"{csv_path.name} contains header only (0 rows).")

    timeseries_rows: List[Dict[str, object]] = []
    if logs_dir.exists():
        for ts_path in sorted(logs_dir.glob("*_timeseries.csv")):
            with ts_path.open("r", encoding="utf-8", newline="") as handle:
                reader = csv.DictReader(handle)
                if reader.fieldnames is None:
                    continue
                missing = [col for col in REQUIRED_TIMESERIES_COLUMNS if col not in reader.fieldnames]
                if missing:
                    raise ValueError(f"{ts_path}: missing timeseries columns: {', '.join(missing)}")
                for idx, row in enumerate(reader, start=2):
                    try:
                        timeseries_rows.append(
                            {
                                "run_id": row["run_id"].strip(),
                                "lock_mode": row["lock_mode"].strip(),
                                "workload": row["workload"].strip(),
                                "thread_count": int(row["thread_count"]),
                                "repetition": int(row["repetition"]),
                                "elapsed_seconds": float(row["elapsed_seconds"]),
                                "interval_throughput_ops_sec": float(row["interval_throughput_ops_sec"]),
                                "interval_throughput_mops": float(row["interval_throughput_mops"]),
                                "cumulative_operations": int(row["cumulative_operations"]),
                                "phase_label": row["phase_label"].strip(),
                                "adaptive_state": row["adaptive_state"].strip(),
                            }
                        )
                    except (KeyError, ValueError, TypeError) as exc:
                        raise ValueError(f"{ts_path}:{idx}: malformed timeseries row") from exc

    transition_rows: List[Dict[str, str]] = []
    if logs_dir.exists():
        for tr_path in sorted(logs_dir.glob("*_adaptive_transitions.csv")):
            with tr_path.open("r", encoding="utf-8", newline="") as handle:
                reader = csv.DictReader(handle)
                if reader.fieldnames is None:
                    continue
                for row in reader:
                    transition_rows.append({k: (v or "").strip() for k, v in row.items()})

    return ValidatedDataset(
        raw_files=raw_files,
        valid_rows=valid_rows,
        failed_rows=failed_rows,
        timeseries_rows=timeseries_rows,
        transition_rows=transition_rows,
        warnings=warnings,
    )


def main(argv: Optional[Sequence[str]] = None) -> int:
    default_results = Path(__file__).resolve().parent.parent / "results"
    parser = argparse.ArgumentParser(description="Validate OpalLock-Bench raw and log CSVs.")
    parser.add_argument("--results-dir", type=Path, default=default_results)
    args = parser.parse_args(list(argv) if argv is not None else None)

    try:
        ds = load_and_validate_results(args.results_dir)
    except ValueError as exc:
        print(f"[validate_results] ERROR: {exc}", file=sys.stderr)
        return 1

    if not ds.raw_files:
        print(
            f"[validate_results] No raw CSV files found in {args.results_dir / 'raw'}. "
            "No measurements recorded yet."
        )
        return 0

    print(
        f"[validate_results] Validated {len(ds.raw_files)} raw CSV file(s): "
        f"{len(ds.valid_rows)} valid run(s), {len(ds.failed_rows)} failed run(s), "
        f"{len(ds.timeseries_rows)} phase-shift timeseries sample(s)."
    )
    for w in ds.warnings:
        print(f"[validate_results] WARNING: {w}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
