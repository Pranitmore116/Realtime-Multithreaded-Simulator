#!/usr/bin/env python3
"""Reproducible research figure generator for OpalLock-Bench.

Generates strictly from validated experimental CSVs into `results/figures/`:
  1. throughput_scalability.png
  2. tail_latency_comparison.png
  3. phase_shift_adaptation.png

Refuses strictly to fabricate data or plots when valid CSVs or time-series
telemetry are absent.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import sys
from typing import Dict, List, Optional, Sequence, Tuple

_THIS_DIR = str(Path(__file__).resolve().parent)
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

from statistics import ComparisonContextKey, ConfigurationStats, compute_all_statistics
from validate_results import ValidatedDataset, load_and_validate_results

LOCK_DISPLAY: Dict[str, str] = {
    "pessimistic_rw": "Shared Mutex (std::shared_mutex)",
    "optimistic_version": "Optimistic Versioned",
    "mcs_exclusive": "MCS Queue Lock",
    "opal_hybrid": "OPAL-Inspired Hybrid",
    "adaptive_extension": "OPAL Hybrid + Adaptive",
}

LOCK_STYLES: Dict[str, Tuple[str, str]] = {
    "adaptive_extension": ("#1f77b4", "o"),
    "opal_hybrid": ("#2ca02c", "s"),
    "optimistic_version": ("#d62728", "^"),
    "mcs_exclusive": ("#ff7f0e", "D"),
    "pessimistic_rw": ("#9467bd", "v"),
}


def _select_scalability_slice(
    stats_list: List[ConfigurationStats],
) -> Optional[Tuple[str, str, int, List[ConfigurationStats]]]:
    """Select one comparable (workload, key_distribution, dataset_size) series across thread counts."""
    buckets: Dict[Tuple[int, str, str, int, float, str], List[ConfigurationStats]] = {}
    for s in stats_list:
        k = (
            s.context.is_smoke_test,
            s.context.workload,
            s.context.key_distribution,
            s.context.dataset_size,
            s.context.target_measurement_seconds,
            s.context.build_type,
        )
        buckets.setdefault(k, []).append(s)

    if not buckets:
        return None
    # Prefer non-smoke, multi-thread comparable group, preferring workload_a/workload_b.
    best_key = max(
        buckets.keys(),
        key=lambda k: (
            1 - k[0],
            len({s.context.thread_count for s in buckets[k]}),
            len(buckets[k]),
            1 if k[1] in ("workload_a", "workload_b") else 0,
        ),
    )
    rows = buckets[best_key]
    return best_key[1], best_key[2], best_key[3], rows


def _select_latency_slice(
    stats_list: List[ConfigurationStats],
) -> Optional[Tuple[ComparisonContextKey, List[ConfigurationStats]]]:
    by_ctx: Dict[ComparisonContextKey, List[ConfigurationStats]] = {}
    for s in stats_list:
        by_ctx.setdefault(s.context, []).append(s)
    if not by_ctx:
        return None
    best_ctx = max(
        by_ctx.keys(),
        key=lambda ctx: (
            1 - ctx.is_smoke_test,
            len(by_ctx[ctx]),
            ctx.thread_count,
            1 if ctx.workload == "workload_a" else 0,
        ),
    )
    return best_ctx, by_ctx[best_ctx]


def generate_figures(results_dir: Path, figures_dir: Path, check_only: bool = False) -> int:
    try:
        ds: ValidatedDataset = load_and_validate_results(results_dir)
    except ValueError as exc:
        print(f"[generate_plots] ERROR: {exc}", file=sys.stderr)
        return 1

    if not ds.valid_rows:
        print(
            "[generate_plots] Skipped figure generation: no validated raw CSV runs exist in "
            f"{results_dir / 'raw'}. No placeholder plots were created."
        )
        return 0

    if check_only:
        print(
            f"[generate_plots] Check OK: {len(ds.valid_rows)} valid run(s), "
            f"{len(ds.timeseries_rows)} timeseries point(s)."
        )
        return 0

    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except ImportError:
        print(
            "[generate_plots] matplotlib is not installed; skipping figure rendering "
            "(install matplotlib>=3.7 to generate PNG plots).",
            file=sys.stderr,
        )
        return 1

    figures_dir.mkdir(parents=True, exist_ok=True)
    stats_list = compute_all_statistics(ds.valid_rows, ds.failed_rows)

    # ------------------------------------------------------------------
    # Figure 1: Throughput Scalability (throughput_scalability.png)
    # ------------------------------------------------------------------
    scal_slice = _select_scalability_slice(stats_list)
    if scal_slice is not None:
        wl, dist, ds_size, rows = scal_slice
        fig, ax = plt.subplots(figsize=(8.0, 5.0), dpi=300)
        by_mode: Dict[str, List[ConfigurationStats]] = {}
        for r in rows:
            by_mode.setdefault(r.lock_mode, []).append(r)

        max_upper = 0.0
        for mode, mrows in sorted(by_mode.items()):
            mrows.sort(key=lambda r: r.context.thread_count)
            xs = [r.context.thread_count for r in mrows]
            ys = [r.mean_throughput_mops for r in mrows]
            yerr_low = [
                (r.mean_throughput_mops - r.ci95_low_mops) if r.ci95_low_mops is not None else 0.0
                for r in mrows
            ]
            yerr_high = [
                (r.ci95_high_mops - r.mean_throughput_mops) if r.ci95_high_mops is not None else 0.0
                for r in mrows
            ]
            for y, eh in zip(ys, yerr_high):
                max_upper = max(max_upper, y + eh)
            label = LOCK_DISPLAY.get(mode, mode)
            color, marker = LOCK_STYLES.get(mode, ("#333333", "o"))
            if any(e > 0.0 for e in yerr_high):
                ax.errorbar(
                    xs,
                    ys,
                    yerr=[yerr_low, yerr_high],
                    color=color,
                    marker=marker,
                    markersize=6.0,
                    linewidth=1.8,
                    capsize=4,
                    label=label,
                )
            else:
                ax.plot(xs, ys, color=color, marker=marker, markersize=6.0, linewidth=1.8, label=label)

        thread_ticks = sorted({r.context.thread_count for r in rows})
        ax.set_xticks(thread_ticks)
        ax.set_xticklabels([str(t) for t in thread_ticks])
        ax.set_xlabel("Thread Count")
        ax.set_ylabel("Throughput (Million ops/sec)")
        ax.set_ylim(bottom=0.0, top=(max_upper * 1.15 if max_upper > 0.0 else 1.0))
        ax.set_title(f"Throughput Scalability — {wl} ({dist}, N={ds_size:,})")
        ax.grid(True, linestyle="--", alpha=0.4)
        ax.legend(frameon=True, loc="upper left")
        fig.tight_layout()
        fig.savefig(figures_dir / "throughput_scalability.png", dpi=300)
        plt.close(fig)
        print(f"[generate_plots] Wrote {figures_dir / 'throughput_scalability.png'}")

    # ------------------------------------------------------------------
    # Figure 2: Tail Latency Comparison (tail_latency_comparison.png)
    # ------------------------------------------------------------------
    lat_slice = _select_latency_slice(stats_list)
    if lat_slice is not None:
        ctx, rows = lat_slice
        rows.sort(key=lambda r: r.lock_mode)
        labels = [LOCK_DISPLAY.get(r.lock_mode, r.lock_mode) for r in rows]
        p50 = [r.mean_p50_us for r in rows]
        p95 = [r.mean_p95_us for r in rows]
        p99 = [r.mean_p99_us for r in rows]

        x_pos = list(range(len(labels)))
        width = 0.25
        fig, ax = plt.subplots(figsize=(9.0, 5.2), dpi=300)
        ax.bar([x - width for x in x_pos], p50, width=width, label="P50")
        ax.bar(x_pos, p95, width=width, label="P95")
        ax.bar([x + width for x in x_pos], p99, width=width, label="P99")
        ax.set_xticks(x_pos)
        ax.set_xticklabels(labels, rotation=15, ha="right")
        ax.set_ylabel("Latency (microseconds)")
        max_lat = max(p50 + p95 + p99) if (p50 or p95 or p99) else 1.0
        ax.set_ylim(bottom=0.0, top=max_lat * 1.12)
        ax.set_title(
            f"Tail Latency Comparison — {ctx.workload} ({ctx.key_distribution}, threads={ctx.thread_count})"
        )
        ax.grid(True, axis="y", linestyle="--", alpha=0.4)
        ax.legend(frameon=True, loc="upper left")
        fig.tight_layout()
        fig.savefig(figures_dir / "tail_latency_comparison.png", dpi=300)
        plt.close(fig)
        print(f"[generate_plots] Wrote {figures_dir / 'tail_latency_comparison.png'}")

    # ------------------------------------------------------------------
    # Figure 3: Phase-Shift Adaptation (phase_shift_adaptation.png)
    # ------------------------------------------------------------------
    if not ds.timeseries_rows:
        print(
            "[generate_plots] Skipped Figure 3 (phase_shift_adaptation.png): "
            "no phase-shift time-series telemetry (*_timeseries.csv) found in results/logs/. "
            "Run `--workload phase-shift` with duration-based timing to collect time-series telemetry."
        )
    else:
        # Prefer verified non-smoke phase-shift runs over any smoke run.
        non_smoke_ids = {
            str(r["run_id"]) for r in ds.valid_rows if int(r["is_smoke_test"]) == 0
        }
        candidate_runs = [
            str(r["run_id"])
            for r in ds.timeseries_rows
            if str(r["run_id"]) in non_smoke_ids and not str(r["run_id"]).startswith("smoke_")
        ]
        if not candidate_runs:
            candidate_runs = [
                str(r["run_id"])
                for r in ds.timeseries_rows
                if not str(r["run_id"]).startswith("smoke_")
            ] or [str(r["run_id"]) for r in ds.timeseries_rows]
        selected_run = candidate_runs[-1]

        run_ts = [r for r in ds.timeseries_rows if str(r["run_id"]) == selected_run]
        selected_threads = max(int(r["thread_count"]) for r in run_ts)
        ts_subset = [
            r for r in run_ts if int(r["thread_count"]) == selected_threads and int(r["repetition"]) == 1
        ]
        if not ts_subset:
            ts_subset = [r for r in run_ts if int(r["thread_count"]) == selected_threads]

        matching_valid = [
            r
            for r in ds.valid_rows
            if str(r["run_id"]) == selected_run and int(r["thread_count"]) == selected_threads
        ]
        dataset_size = int(matching_valid[0]["dataset_size"]) if matching_valid else 0

        fig, ax = plt.subplots(figsize=(9.6, 5.6), dpi=300)
        by_mode_ts: Dict[str, List[Dict[str, object]]] = {}
        for row in ts_subset:
            by_mode_ts.setdefault(str(row["lock_mode"]), []).append(row)

        transition_x: Optional[float] = None
        max_y = 0.0
        for mode, pts in sorted(by_mode_ts.items()):
            pts.sort(key=lambda p: float(p["elapsed_seconds"]))
            xs = [float(p["elapsed_seconds"]) for p in pts]
            ys = [float(p["interval_throughput_mops"]) for p in pts]
            max_y = max([max_y, *ys])
            color, marker = LOCK_STYLES.get(mode, ("#333333", "o"))
            ax.plot(
                xs,
                ys,
                color=color,
                marker=marker,
                markersize=4.8,
                linewidth=1.8,
                label=LOCK_DISPLAY.get(mode, mode),
            )
            for p in pts:
                if transition_x is None and p["phase_label"] == "phase_2_write_heavy":
                    transition_x = float(p["elapsed_seconds"])

        if transition_x is not None:
            ax.axvline(
                transition_x,
                color="red",
                linestyle="--",
                linewidth=1.5,
                label="Phase 1 -> Phase 2 Transition",
            )

        # Downsample dense adaptive transitions (>= 0.35s spacing, keeping final regime lock-in)
        # so the legend labels switches cleanly without cluttering Phase 1.
        raw_switch_times = sorted(
            float(tr["timestamp_ns"]) / 1e9
            for tr in ds.transition_rows
            if tr.get("run_id") == selected_run
            and tr.get("thread_count", str(selected_threads)) == str(selected_threads)
            and tr.get("repetition") == "1"
        )
        plotted_switches: List[float] = []
        for t_sec in raw_switch_times:
            if not plotted_switches or (t_sec - plotted_switches[-1]) >= 0.35:
                plotted_switches.append(t_sec)
        if raw_switch_times and raw_switch_times[-1] not in plotted_switches:
            if len(plotted_switches) >= 2 and (raw_switch_times[-1] - plotted_switches[-1]) < 0.20:
                plotted_switches[-1] = raw_switch_times[-1]
            else:
                plotted_switches.append(raw_switch_times[-1])

        for idx, t_sec in enumerate(plotted_switches):
            ax.axvline(
                t_sec,
                color="gray",
                linestyle=":",
                linewidth=1.1,
                alpha=0.7,
                label="Adaptive Mode Switch" if idx == 0 else None,
            )

        ax.set_xlabel("Elapsed Time (seconds)")
        ax.set_ylabel("Interval Throughput (Million ops/sec)")
        ax.set_ylim(bottom=0.0, top=(max_y * 1.15 if max_y > 0.0 else 1.0))
        if dataset_size > 0:
            title = f"Phase-Shift Workload Adaptation Over Time (N={dataset_size:,}, Threads={selected_threads})"
        else:
            title = f"Phase-Shift Workload Adaptation Over Time (Threads={selected_threads})"
        ax.grid(True, linestyle="--", alpha=0.4)
        ax.legend(
            frameon=True,
            loc="lower center",
            bbox_to_anchor=(0.5, 1.02),
            ncol=3,
            fontsize=8.5,
        )
        fig.suptitle(title, y=0.98, fontsize=12)
        fig.tight_layout(rect=(0.0, 0.0, 1.0, 0.94))
        fig.savefig(figures_dir / "phase_shift_adaptation.png", dpi=300)
        plt.close(fig)
        print(f"[generate_plots] Wrote {figures_dir / 'phase_shift_adaptation.png'}")

    return 0


def main(argv: Optional[Sequence[str]] = None) -> int:
    default_root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description="Generate OpalLock-Bench research figures.")
    parser.add_argument("--results-dir", type=Path, default=default_root / "results")
    parser.add_argument("--figures-dir", type=Path, default=default_root / "results" / "figures")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(list(argv) if argv is not None else None)
    return generate_figures(args.results_dir, args.figures_dir, check_only=args.check)


if __name__ == "__main__":
    raise SystemExit(main())
