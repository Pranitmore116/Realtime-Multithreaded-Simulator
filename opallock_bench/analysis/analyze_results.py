#!/usr/bin/env python3
"""End-to-end statistical report and research findings generator for OpalLock-Bench."""

from __future__ import annotations

import argparse
import csv
from pathlib import Path
import sys
from typing import Dict, List, Optional, Sequence

_THIS_DIR = str(Path(__file__).resolve().parent)
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

from statistics import ConfigurationStats, compute_all_statistics
from validate_results import ValidatedDataset, load_and_validate_results


def write_summary_csv(stats_list: List[ConfigurationStats], out_path: Path) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    header = [
        "is_smoke_test",
        "workload",
        "key_distribution",
        "zipf_theta",
        "thread_count",
        "dataset_size",
        "measurement_seconds",
        "build_type",
        "lock_mode",
        "n_valid",
        "n_failed",
        "mean_throughput_ops_sec",
        "median_throughput_ops_sec",
        "std_throughput_ops_sec",
        "min_throughput_ops_sec",
        "max_throughput_ops_sec",
        "cv_throughput_pct",
        "mean_throughput_mops",
        "ci95_low_mops",
        "ci95_high_mops",
        "mean_p50_us",
        "mean_p95_us",
        "mean_p99_us",
        "mean_optimistic_abort_rate",
        "mean_avg_batch_size",
        "total_smo_count",
        "mean_adaptive_transitions",
        "rel_throughput_vs_rw_pct",
        "rel_p99_reduction_vs_rw_pct",
        "statistical_note",
    ]
    with out_path.open("w", encoding="utf-8", newline="") as handle:
        writer = csv.writer(handle)
        writer.writerow(header)
        for s in stats_list:
            writer.writerow([
                s.context.is_smoke_test,
                s.context.workload,
                s.context.key_distribution,
                f"{s.context.zipf_theta:.4f}",
                s.context.thread_count,
                s.context.dataset_size,
                f"{s.context.target_measurement_seconds:.4f}",
                s.context.build_type,
                s.lock_mode,
                s.n_valid,
                s.n_failed,
                f"{s.mean_throughput_ops:.4f}",
                f"{s.median_throughput_ops:.4f}",
                f"{s.std_throughput_ops:.4f}",
                f"{s.min_throughput_ops:.4f}",
                f"{s.max_throughput_ops:.4f}",
                f"{s.cv_throughput_pct:.4f}",
                f"{s.mean_throughput_mops:.6f}",
                "" if s.ci95_low_mops is None else f"{s.ci95_low_mops:.6f}",
                "" if s.ci95_high_mops is None else f"{s.ci95_high_mops:.6f}",
                f"{s.mean_p50_us:.4f}",
                f"{s.mean_p95_us:.4f}",
                f"{s.mean_p99_us:.4f}",
                "" if s.mean_optimistic_abort_rate is None else f"{s.mean_optimistic_abort_rate:.6f}",
                f"{s.mean_avg_batch_size:.4f}",
                s.total_smo_count,
                f"{s.mean_adaptive_transitions:.4f}",
                "" if s.rel_throughput_vs_rw_pct is None else f"{s.rel_throughput_vs_rw_pct:.4f}",
                "" if s.rel_p99_reduction_vs_rw_pct is None else f"{s.rel_p99_reduction_vs_rw_pct:.4f}",
                s.statistical_note,
            ])


def _format_pending_findings(ds: ValidatedDataset) -> str:
    return (
        "# OpalLock-Bench Research Findings\n\n"
        "> **Status: PENDING EXPERIMENTAL DATA (0 Valid Benchmark Runs Executed Locally).**\n\n"
        "No validated benchmark CSV rows exist under `opallock_bench/results/raw/` yet. "
        "Per project research integrity rules, zero synthetic measurements, confidence intervals, "
        "or performance claims have been generated.\n\n"
        "## Summary of Experimental Readiness\n\n"
        f"- **Raw CSV files inspected:** {len(ds.raw_files)}\n"
        f"- **Valid completed runs:** {len(ds.valid_rows)}\n"
        f"- **Failed/incomplete runs:** {len(ds.failed_rows)}\n"
        f"- **Phase-shift time-series points:** {len(ds.timeseries_rows)}\n\n"
        "## Planned Analysis Topics (Awaiting Real Execution Logs)\n\n"
        "Once CMake + a C++20 compiler execute `run_all.sh` (or `run_all.ps1`), "
        "`analyze_results.py` will populate each section strictly from validated measurements:\n\n"
        "1. **Throughput scalability:** Pending multi-thread sweep (`1, 2, 4, 8, 16`) with 95% Student-$t$ CIs.\n"
        "2. **Read-heavy workload behavior (`Workload B`, 95% GET / 5% UPDATE):** Pending.\n"
        "3. **Update-heavy workload behavior (`Workload A`, 50% GET / 50% UPDATE):** Pending.\n"
        "4. **Scan-heavy workload behavior (`Workload E`, custom 95% RANGE_SCAN / 5% INSERT):** Pending.\n"
        "5. **Tail latency (`P50`, `P95`, `P99` in microseconds):** Pending.\n"
        "6. **MCS locking behavior:** Pending exclusive queue contention and wait telemetry.\n"
        "7. **Optimistic read success and abort behavior:** Pending abort-rate and fallback counts.\n"
        "8. **Update batching effectiveness (`UpdateBatcher`):** Pending average/max batch sizes and queue wait.\n"
        "9. **Structural modification overhead (`leaf_splits`, `internal_splits`, `root_splits`):** Pending.\n"
        "10. **Adaptive phase-controller behavior (`AdaptivePhaseController`):** Pending state transition & dwell-time telemetry.\n"
    )


def _format_measured_findings(ds: ValidatedDataset, stats_list: List[ConfigurationStats]) -> str:
    lines: List[str] = [
        "# OpalLock-Bench Research Findings",
        "",
        "Generated automatically from validated raw benchmark CSV measurements.",
        "",
        "## Dataset & Run Overview",
        "",
        f"- **Raw CSV files analyzed:** {len(ds.raw_files)}",
        f"- **Valid completed runs:** {len(ds.valid_rows)}",
        f"- **Failed/incomplete runs:** {len(ds.failed_rows)}",
        f"- **Comparable configuration groups:** {len(stats_list)}",
        "",
        "## Per-Configuration Statistical Table",
        "",
        "| Smoke | Workload | Dist | Threads | Lock Mode | n | Mean (Mops/s) | 95% t-CI (Mops/s) | CV (%) | P50 (us) | P99 (us) | vs RW Tput | vs RW P99 Red. | Note |",
        "|---|---|---|---|---|---:|---:|---|---:|---:|---:|---:|---:|---|",
    ]

    for s in stats_list:
        ci_str = (
            f"[{s.ci95_low_mops:.3f}, {s.ci95_high_mops:.3f}]"
            if s.ci95_low_mops is not None and s.ci95_high_mops is not None
            else "unavailable (n<2)"
        )
        rel_t = f"{s.rel_throughput_vs_rw_pct:+.2f}%" if s.rel_throughput_vs_rw_pct is not None else "unavailable"
        rel_l = f"{s.rel_p99_reduction_vs_rw_pct:+.2f}%" if s.rel_p99_reduction_vs_rw_pct is not None else "unavailable"
        lines.append(
            f"| {s.context.is_smoke_test} | {s.context.workload} | {s.context.key_distribution} | "
            f"{s.context.thread_count} | {s.lock_mode} | {s.n_valid} | {s.mean_throughput_mops:.4f} | "
            f"{ci_str} | {s.cv_throughput_pct:.2f} | {s.mean_p50_us:.2f} | {s.mean_p99_us:.2f} | "
            f"{rel_t} | {rel_l} | {s.statistical_note} |"
        )

    def section_for_workload(wl: str) -> List[ConfigurationStats]:
        return [s for s in stats_list if s.context.workload == wl]

    lines.extend(["", "## Structured Analysis Across Research Dimensions", ""])

    # 1. Throughput scalability
    lines.append("### 1. Throughput Scalability")
    by_threads: Dict[int, List[ConfigurationStats]] = {}
    for s in stats_list:
        by_threads.setdefault(s.context.thread_count, []).append(s)
    if len(by_threads) <= 1:
        lines.append(
            "- **Observation:** Only a single thread count was present in the validated dataset; "
            "multi-thread scalability trends remain inconclusive until >= 2 thread counts are executed."
        )
    else:
        for tc in sorted(by_threads):
            best = max(by_threads[tc], key=lambda x: x.mean_throughput_mops)
            lines.append(
                f"- **Threads={tc}:** Highest measured mean throughput was `{best.lock_mode}` on "
                f"`{best.context.workload}/{best.context.key_distribution}` at `{best.mean_throughput_mops:.4f} Mops/s` (n={best.n_valid})."
            )

    # 2-4. Read-heavy, Update-heavy, Scan-heavy
    for title, wl_id in (
        ("2. Read-Heavy Workload Behavior (`workload_b`)", "workload_b"),
        ("3. Update-Heavy Workload Behavior (`workload_a`)", "workload_a"),
        ("4. Scan-Heavy Workload Behavior (`workload_e`)", "workload_e"),
    ):
        lines.extend(["", f"### {title}"])
        rows = section_for_workload(wl_id)
        if not rows:
            lines.append(f"- No validated runs recorded for `{wl_id}`.")
        else:
            for s in rows:
                rel = (
                    f", {s.rel_throughput_vs_rw_pct:+.2f}% vs `pessimistic_rw`"
                    if s.rel_throughput_vs_rw_pct is not None
                    else ""
                )
                lines.append(
                    f"- `{s.lock_mode}` (t={s.context.thread_count}, {s.context.key_distribution}, n={s.n_valid}): "
                    f"mean `{s.mean_throughput_mops:.4f} Mops/s`{rel}, P99 `{s.mean_p99_us:.2f} us`."
                )

    # 5. Tail latency
    lines.extend(["", "### 5. Tail Latency (`P50`, `P95`, `P99`)"])
    for s in stats_list:
        lines.append(
            f"- `{s.context.workload}` | `{s.lock_mode}` | t={s.context.thread_count}: "
            f"P50=`{s.mean_p50_us:.2f} us`, P95=`{s.mean_p95_us:.2f} us`, P99=`{s.mean_p99_us:.2f} us`."
        )

    # 6. MCS locking behavior
    mcs_rows = [s for s in stats_list if s.lock_mode == "mcs_exclusive"]
    lines.extend(["", "### 6. MCS Locking Behavior (`mcs_exclusive`)"])
    if not mcs_rows:
        lines.append("- No validated `mcs_exclusive` runs present.")
    else:
        for s in mcs_rows:
            lines.append(
                f"- `{s.context.workload}` (t={s.context.thread_count}): `{s.mean_throughput_mops:.4f} Mops/s`, "
                f"P99=`{s.mean_p99_us:.2f} us` (exclusive per-partition queue synchronization)."
            )

    # 7. Optimistic read success & abort behavior
    opt_rows = [s for s in stats_list if s.mean_optimistic_abort_rate is not None]
    lines.extend(["", "### 7. Optimistic Read Success and Abort Behavior"])
    if not opt_rows:
        lines.append("- No optimistic read telemetry recorded.")
    else:
        for s in opt_rows:
            lines.append(
                f"- `{s.context.workload}` | `{s.lock_mode}` | t={s.context.thread_count}: "
                f"mean optimistic abort rate = `{s.mean_optimistic_abort_rate * 100.0:.2f}%`."
            )

    # 8. Update batching effectiveness
    batch_rows = [s for s in stats_list if s.lock_mode in ("opal_hybrid", "adaptive_extension")]
    lines.extend(["", "### 8. Update Batching Effectiveness"])
    if not batch_rows:
        lines.append("- No OPAL-inspired hybrid runs present.")
    else:
        for s in batch_rows:
            lines.append(
                f"- `{s.context.workload}` | `{s.lock_mode}` | t={s.context.thread_count}: "
                f"mean batch size = `{s.mean_avg_batch_size:.2f}` updates/batch."
            )

    # 9. Structural modification overhead
    lines.extend(["", "### 9. Structural Modification Overhead"])
    smo_rows = [s for s in stats_list if s.total_smo_count > 0]
    if not smo_rows:
        lines.append("- Zero B+ Tree structural splits occurred in the recorded workloads (`total_smo_count == 0`).")
    else:
        for s in smo_rows:
            lines.append(
                f"- `{s.context.workload}` | `{s.lock_mode}` | t={s.context.thread_count}: "
                f"`{s.total_smo_count}` total splits across {s.n_valid} run(s)."
            )

    # 10. Adaptive controller behavior
    adap_rows = [s for s in stats_list if s.lock_mode == "adaptive_extension"]
    lines.extend(["", "### 10. Adaptive Phase-Controller Behavior (`adaptive_extension`)"])
    if not adap_rows:
        lines.append("- No `adaptive_extension` runs present.")
    else:
        for s in adap_rows:
            lines.append(
                f"- `{s.context.workload}` (t={s.context.thread_count}): mean state transitions = "
                f"`{s.mean_adaptive_transitions:.2f}`."
            )

    lines.extend([
        "",
        "### Methodological Caveat",
        "",
        "- Statistical comparisons treat each independent repetition (`n_valid`) as one experimental unit. "
        "Where `n_valid < 5` or `is_smoke_test == 1`, findings are exploratory and cannot support generalizable significance claims.",
    ])
    return "\n".join(lines) + "\n"


def run_analysis(results_dir: Path, write_outputs: bool = True) -> int:
    try:
        ds = load_and_validate_results(results_dir)
    except ValueError as exc:
        print(f"[analyze_results] ERROR: {exc}", file=sys.stderr)
        return 1

    findings_path = results_dir / "summary" / "research_findings.md"
    summary_csv_path = results_dir / "summary" / "statistical_summary.csv"

    if not ds.valid_rows:
        print("[analyze_results] No valid raw CSV measurements found; writing pending research_findings.md.")
        if write_outputs:
            findings_path.parent.mkdir(parents=True, exist_ok=True)
            findings_path.write_text(_format_pending_findings(ds), encoding="utf-8")
        return 0

    stats_list = compute_all_statistics(ds.valid_rows, ds.failed_rows)
    if write_outputs:
        write_summary_csv(stats_list, summary_csv_path)
        findings_path.write_text(_format_measured_findings(ds, stats_list), encoding="utf-8")
    print(
        f"[analyze_results] Analyzed {len(ds.valid_rows)} valid run(s) across "
        f"{len(stats_list)} comparable group(s)."
    )
    return 0


def main(argv: Optional[Sequence[str]] = None) -> int:
    default_results = Path(__file__).resolve().parent.parent / "results"
    parser = argparse.ArgumentParser(description="Statistical analyzer for OpalLock-Bench.")
    parser.add_argument("--results-dir", type=Path, default=default_results)
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args(list(argv) if argv is not None else None)
    return run_analysis(args.results_dir, write_outputs=not args.dry_run)


if __name__ == "__main__":
    raise SystemExit(main())
