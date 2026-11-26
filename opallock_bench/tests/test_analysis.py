#!/usr/bin/env python3
"""Unit tests for OpalLock-Bench Phase 5 statistical analysis, validation, and plotting.

Uses strictly temporary directories inside tempfile.TemporaryDirectory so tests
never create fake benchmark outputs under opallock_bench/results/.
"""

from __future__ import annotations

import csv
import math
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

ANALYSIS_DIR = Path(__file__).resolve().parent.parent / "analysis"
if str(ANALYSIS_DIR) not in sys.path:
    sys.path.insert(0, str(ANALYSIS_DIR))

import analyze_results
import generate_plots
import statistics as bench_stats
import validate_results


def _make_raw_row(
    *,
    run_id: str = "run_test_001",
    lock_mode: str = "opal_hybrid",
    workload: str = "workload_a",
    thread_count: int = 4,
    repetition_index: int = 1,
    throughput_ops_per_sec: float = 2_000_000.0,
    p50_ns: float = 1_500.0,
    p95_ns: float = 4_000.0,
    p99_ns: float = 8_000.0,
    is_smoke_test: int = 0,
    run_status: str = "ok",
    key_distribution: str = "zipfian",
    zipf_theta: float = 0.99,
    dataset_size: int = 1_000_000,
    target_measurement_seconds: float = 30.0,
    build_type: str = "Release",
    optimistic_attempts: int = 100,
    optimistic_aborts: int = 5,
    avg_batch_size: float = 3.5,
    smo_total: int = 0,
    adaptive_transitions: int = 0,
) -> dict[str, object]:
    mops = throughput_ops_per_sec / 1_000_000.0
    provenance = (
        "original_extension"
        if lock_mode == "adaptive_extension"
        else ("opal_inspired" if lock_mode == "opal_hybrid" else "baseline")
    )
    adaptive_enabled = 1 if lock_mode == "adaptive_extension" else 0
    return {
        "run_id": run_id,
        "timestamp_iso8601": "2026-11-27T00:00:00Z",
        "is_smoke_test": is_smoke_test,
        "run_status": run_status,
        "failure_reason": "" if run_status == "ok" else "synthetic_test_failure",
        "lock_mode": lock_mode,
        "lock_provenance": provenance,
        "adaptive_enabled": adaptive_enabled,
        "workload": workload,
        "thread_count": thread_count,
        "dataset_size": dataset_size,
        "key_distribution": key_distribution,
        "zipf_theta": zipf_theta,
        "range_scan_length": 20,
        "random_seed": 42,
        "warmup_seconds": 10.0,
        "target_measurement_seconds": target_measurement_seconds,
        "actual_elapsed_seconds": 30.0 if run_status == "ok" else 0.0,
        "repetition_index": repetition_index,
        "total_operations": int(throughput_ops_per_sec * 30.0) if run_status == "ok" else 0,
        "throughput_ops_per_sec": throughput_ops_per_sec,
        "throughput_mops": mops,
        "latency_samples": 1000,
        "latency_sample_stride": 64,
        "mean_ns": p50_ns * 1.2,
        "p50_ns": p50_ns,
        "p95_ns": p95_ns,
        "p99_ns": p99_ns,
        "max_ns": p99_ns * 2.0,
        "read_operations": 500,
        "write_operations": 500,
        "optimistic_attempts": optimistic_attempts,
        "optimistic_successes": optimistic_attempts - optimistic_aborts,
        "optimistic_aborts": optimistic_aborts,
        "optimistic_retries": optimistic_aborts,
        "fallback_count": 0,
        "batches_submitted": 100,
        "batches_processed": 100,
        "batches_formed": 30,
        "avg_batch_size": avg_batch_size,
        "max_batch_size": 16,
        "queue_wait_avg_ns": 120.0,
        "mcs_acquisitions": 0,
        "mcs_wait_avg_ns": 0.0,
        "leaf_splits": smo_total,
        "internal_splits": 0,
        "root_splits": 0,
        "smo_total": smo_total,
        "adaptive_transitions": adaptive_transitions,
        "adaptive_time_low_ms": 10.0,
        "adaptive_time_moderate_ms": 10.0,
        "adaptive_time_high_ms": 10.0,
        "compiler": "test_compiler",
        "cpp_standard": "202002L",
        "build_type": build_type,
        "optimization_flags": "-O3",
        "git_commit": "deadbeef",
        "cpu_model": "Test CPU",
        "physical_cores": "2",
        "logical_cores": "4",
        "total_ram_mib": "8192",
        "os_kernel": "TestOS",
        "cpu_affinity": "not_pinned",
        "frequency_scaling": "unknown",
    }


def _write_raw_csv(path: Path, rows: list[dict[str, object]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(validate_results.REQUIRED_RAW_COLUMNS))
        writer.writeheader()
        for row in rows:
            writer.writerow(row)


class ValidateResultsTests(unittest.TestCase):
    def test_empty_results_dir_returns_zero_rows(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = Path(tmp)
            ds = validate_results.load_and_validate_results(res)
            self.assertEqual(len(ds.raw_files), 0)
            self.assertEqual(len(ds.valid_rows), 0)
            self.assertEqual(len(ds.failed_rows), 0)
            self.assertEqual(validate_results.main(["--results-dir", str(res)]), 0)

    def test_separates_valid_and_failed_rows_and_loads_timeseries(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = Path(tmp)
            _write_raw_csv(
                res / "raw" / "test_raw.csv",
                [
                    _make_raw_row(repetition_index=1, run_status="ok"),
                    _make_raw_row(repetition_index=2, run_status="failed", throughput_ops_per_sec=0.0),
                ],
            )
            ts_path = res / "logs" / "run_test_001_timeseries.csv"
            ts_path.parent.mkdir(parents=True, exist_ok=True)
            with ts_path.open("w", encoding="utf-8", newline="") as handle:
                writer = csv.DictWriter(handle, fieldnames=list(validate_results.REQUIRED_TIMESERIES_COLUMNS))
                writer.writeheader()
                writer.writerow(
                    {
                        "run_id": "run_test_001",
                        "lock_mode": "opal_hybrid",
                        "workload": "phase_shift",
                        "thread_count": 4,
                        "repetition": 1,
                        "elapsed_seconds": 0.5,
                        "interval_throughput_ops_sec": 1500000.0,
                        "interval_throughput_mops": 1.5,
                        "cumulative_operations": 750000,
                        "phase_label": "phase_1_read_mostly",
                        "adaptive_state": "LOW_CONTENTION",
                    }
                )

            ds = validate_results.load_and_validate_results(res)
            self.assertEqual(len(ds.valid_rows), 1)
            self.assertEqual(len(ds.failed_rows), 1)
            self.assertEqual(len(ds.timeseries_rows), 1)
            self.assertAlmostEqual(float(ds.timeseries_rows[0]["interval_throughput_mops"]), 1.5)

    def test_rejects_missing_required_columns(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = Path(tmp)
            bad = res / "raw" / "bad_raw.csv"
            bad.parent.mkdir(parents=True, exist_ok=True)
            bad.write_text("run_id,lock_mode\nx,opal_hybrid\n", encoding="utf-8")
            with self.assertRaises(ValueError):
                validate_results.load_and_validate_results(res)


class StatisticsTests(unittest.TestCase):
    def test_exact_summary_metrics_and_student_t_ci(self) -> None:
        # Three repetitions with moderate spread so CI bounds stay strictly positive.
        rows = [
            _make_raw_row(repetition_index=1, throughput_ops_per_sec=9_500_000.0, p50_ns=1_000.0, p99_ns=5_000.0),
            _make_raw_row(repetition_index=2, throughput_ops_per_sec=10_000_000.0, p50_ns=2_000.0, p99_ns=6_000.0),
            _make_raw_row(repetition_index=3, throughput_ops_per_sec=10_500_000.0, p50_ns=3_000.0, p99_ns=7_000.0),
        ]
        failed = [_make_raw_row(repetition_index=4, run_status="failed", throughput_ops_per_sec=0.0)]
        stats_list = bench_stats.compute_all_statistics(rows, failed)
        self.assertEqual(len(stats_list), 1)
        s = stats_list[0]
        self.assertEqual(s.n_valid, 3)
        self.assertEqual(s.n_failed, 1)
        self.assertAlmostEqual(s.mean_throughput_mops, 10.0, places=6)
        self.assertAlmostEqual(s.median_throughput_ops, 10_000_000.0, places=4)
        self.assertAlmostEqual(s.std_throughput_ops, 500_000.0, places=4)
        self.assertAlmostEqual(s.cv_throughput_pct, 5.0, places=4)
        expected_hw = bench_stats.t_critical_95(2) * (0.5 / math.sqrt(3.0))
        self.assertIsNotNone(s.ci95_low_mops)
        self.assertIsNotNone(s.ci95_high_mops)
        self.assertAlmostEqual(s.ci95_low_mops, 10.0 - expected_hw, places=5)
        self.assertAlmostEqual(s.ci95_high_mops, 10.0 + expected_hw, places=5)
        self.assertAlmostEqual(s.mean_p50_us, 2.0, places=6)
        self.assertAlmostEqual(s.mean_p99_us, 6.0, places=6)
        self.assertIn("small n caution", s.statistical_note)

        # Wide-spread CI clamps negative lower bound at 0.0 Mops/s.
        wide_rows = [
            _make_raw_row(repetition_index=1, throughput_ops_per_sec=1_000_000.0),
            _make_raw_row(repetition_index=2, throughput_ops_per_sec=2_000_000.0),
            _make_raw_row(repetition_index=3, throughput_ops_per_sec=3_000_000.0),
        ]
        wide_stat = bench_stats.compute_all_statistics(wide_rows)[0]
        self.assertEqual(wide_stat.ci95_low_mops, 0.0)

    def test_single_repetition_has_no_ci_and_context_separation_prevents_mismatch(self) -> None:
        rows = [
            # Full benchmark baseline: pessimistic_rw, zipfian, threads=4
            _make_raw_row(
                lock_mode="pessimistic_rw",
                throughput_ops_per_sec=1_000_000.0,
                p99_ns=20_000.0,
                key_distribution="zipfian",
                is_smoke_test=0,
            ),
            # Matching opal_hybrid context
            _make_raw_row(
                lock_mode="opal_hybrid",
                throughput_ops_per_sec=1_500_000.0,
                p99_ns=10_000.0,
                key_distribution="zipfian",
                is_smoke_test=0,
            ),
            # Different context (smoke test / uniform): must NOT compare against full zipfian RW
            _make_raw_row(
                lock_mode="opal_hybrid",
                throughput_ops_per_sec=3_000_000.0,
                p99_ns=5_000.0,
                key_distribution="uniform",
                is_smoke_test=1,
            ),
        ]
        stats_list = bench_stats.compute_all_statistics(rows)
        self.assertEqual(len(stats_list), 3)
        by_key = {(s.context.is_smoke_test, s.context.key_distribution, s.lock_mode): s for s in stats_list}

        opal_match = by_key[(0, "zipfian", "opal_hybrid")]
        self.assertIsNone(opal_match.ci95_low_mops)
        self.assertAlmostEqual(opal_match.rel_throughput_vs_rw_pct, 50.0, places=4)
        self.assertAlmostEqual(opal_match.rel_p99_reduction_vs_rw_pct, 50.0, places=4)

        smoke_other = by_key[(1, "uniform", "opal_hybrid")]
        self.assertIsNone(smoke_other.rel_throughput_vs_rw_pct)
        self.assertIn("SMOKE TEST", smoke_other.statistical_note)


class AnalyzeAndPlotTests(unittest.TestCase):
    def test_analyze_pending_writes_honest_pending_markdown(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = Path(tmp)
            rc = analyze_results.run_analysis(res, write_outputs=True)
            self.assertEqual(rc, 0)
            findings = (res / "summary" / "research_findings.md").read_text(encoding="utf-8")
            self.assertIn("PENDING EXPERIMENTAL DATA", findings)
            self.assertFalse((res / "summary" / "statistical_summary.csv").exists())

    def test_analyze_measured_writes_summary_csv_and_ten_topic_findings(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = Path(tmp)
            _write_raw_csv(
                res / "raw" / "suite_raw.csv",
                [
                    _make_raw_row(lock_mode="pessimistic_rw", repetition_index=1, throughput_ops_per_sec=1_000_000.0, p99_ns=20_000.0),
                    _make_raw_row(lock_mode="pessimistic_rw", repetition_index=2, throughput_ops_per_sec=1_100_000.0, p99_ns=18_000.0),
                    _make_raw_row(lock_mode="opal_hybrid", repetition_index=1, throughput_ops_per_sec=2_000_000.0, p99_ns=8_000.0),
                    _make_raw_row(lock_mode="opal_hybrid", repetition_index=2, throughput_ops_per_sec=2_200_000.0, p99_ns=9_000.0),
                ],
            )
            rc = analyze_results.run_analysis(res, write_outputs=True)
            self.assertEqual(rc, 0)
            summary_csv = res / "summary" / "statistical_summary.csv"
            self.assertTrue(summary_csv.exists())
            with summary_csv.open("r", encoding="utf-8", newline="") as handle:
                rows = list(csv.DictReader(handle))
            self.assertEqual(len(rows), 2)
            findings = (res / "summary" / "research_findings.md").read_text(encoding="utf-8")
            self.assertIn("1. Throughput Scalability", findings)
            self.assertIn("8. Update Batching Effectiveness", findings)
            self.assertIn("10. Adaptive Phase-Controller Behavior", findings)

    def test_generate_plots_skips_cleanly_without_raw_data(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = Path(tmp) / "results"
            figs = res / "figures"
            rc = generate_plots.generate_figures(res, figs, check_only=False)
            self.assertEqual(rc, 0)
            self.assertFalse((figs / "throughput_scalability.png").exists())
            self.assertFalse((figs / "tail_latency_comparison.png").exists())
            self.assertFalse((figs / "phase_shift_adaptation.png").exists())

    def test_generate_plots_reports_missing_matplotlib_cleanly_when_csv_exists(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            res = Path(tmp) / "results"
            figs = res / "figures"
            _write_raw_csv(
                res / "raw" / "one_raw.csv",
                [_make_raw_row(lock_mode="opal_hybrid", throughput_ops_per_sec=1_500_000.0)],
            )
            # --check succeeds without requiring matplotlib.
            self.assertEqual(generate_plots.generate_figures(res, figs, check_only=True), 0)
            with mock.patch.dict(sys.modules, {"matplotlib": None}):
                rc = generate_plots.generate_figures(res, figs, check_only=False)
                self.assertEqual(rc, 1)


if __name__ == "__main__":
    unittest.main()
