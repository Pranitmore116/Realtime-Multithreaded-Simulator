#!/usr/bin/env python3
"""Statistical analysis utilities for OpalLock-Bench experimental runs.

Experimental unit rule:
  Each independent repetition run (`run_status == 'ok'`) is treated as one
  statistical observation (n = number of valid repetitions). Individual
  operations inside a run are never treated as independent samples.
"""

from __future__ import annotations

from dataclasses import dataclass
import math
from typing import Dict, Iterable, List, Optional, Sequence, Tuple


def _mean(values: Sequence[float]) -> float:
    if not values:
        raise ValueError("mean requires at least one value")
    return math.fsum(values) / float(len(values))


def _median(values: Sequence[float]) -> float:
    if not values:
        raise ValueError("median requires at least one value")
    ordered = sorted(values)
    n = len(ordered)
    mid = n // 2
    if n % 2 == 1:
        return ordered[mid]
    return 0.5 * (ordered[mid - 1] + ordered[mid])


def _sample_stdev(values: Sequence[float]) -> float:
    n = len(values)
    if n < 2:
        raise ValueError("sample stdev requires at least two values")
    mu = _mean(values)
    sse = math.fsum((x - mu) ** 2 for x in values)
    return math.sqrt(sse / float(n - 1))

# Two-sided 95% Student's t critical values (alpha = 0.05 -> p = 0.975) for df = 1..30.
T_CRIT_95: Dict[int, float] = {
    1: 12.706205,
    2: 4.302653,
    3: 3.182446,
    4: 2.776445,
    5: 2.570582,
    6: 2.446912,
    7: 2.364624,
    8: 2.306004,
    9: 2.262157,
    10: 2.228139,
    11: 2.200985,
    12: 2.178813,
    13: 2.160369,
    14: 2.144787,
    15: 2.131450,
    16: 2.119905,
    17: 2.109816,
    18: 2.100922,
    19: 2.093024,
    20: 2.085963,
    21: 2.079614,
    22: 2.073873,
    23: 2.068658,
    24: 2.063899,
    25: 2.059539,
    26: 2.055529,
    27: 2.051831,
    28: 2.048407,
    29: 2.045230,
    30: 2.042272,
}


def t_critical_95(df: int) -> float:
    """Return two-sided 95% Student's t critical value for degrees of freedom `df`."""
    if df <= 0:
        raise ValueError("Degrees of freedom must be >= 1")
    if df in T_CRIT_95:
        return T_CRIT_95[df]
    # Smooth 1/df interpolation toward z_0.975 = 1.959964 for large df > 30.
    return 1.959964 + (T_CRIT_95[30] - 1.959964) * (30.0 / float(df))


@dataclass(frozen=True)
class ComparisonContextKey:
    """Identifies a strictly comparable experimental condition."""

    is_smoke_test: int
    workload: str
    thread_count: int
    dataset_size: int
    key_distribution: str
    zipf_theta: float
    target_measurement_seconds: float
    build_type: str


@dataclass
class ConfigurationStats:
    context: ComparisonContextKey
    lock_mode: str
    n_valid: int
    n_failed: int
    mean_throughput_ops: float
    median_throughput_ops: float
    std_throughput_ops: float
    min_throughput_ops: float
    max_throughput_ops: float
    cv_throughput_pct: float
    mean_throughput_mops: float
    ci95_low_mops: Optional[float]
    ci95_high_mops: Optional[float]
    mean_p50_us: float
    mean_p95_us: float
    mean_p99_us: float
    mean_optimistic_abort_rate: Optional[float]
    mean_avg_batch_size: float
    total_smo_count: int
    mean_adaptive_transitions: float
    rel_throughput_vs_rw_pct: Optional[float]
    rel_p99_reduction_vs_rw_pct: Optional[float]
    statistical_note: str


def context_of_row(row: Dict[str, object]) -> ComparisonContextKey:
    return ComparisonContextKey(
        is_smoke_test=int(row["is_smoke_test"]),
        workload=str(row["workload"]),
        thread_count=int(row["thread_count"]),
        dataset_size=int(row["dataset_size"]),
        key_distribution=str(row["key_distribution"]),
        zipf_theta=round(float(row["zipf_theta"]), 6),
        target_measurement_seconds=round(float(row["target_measurement_seconds"]), 6),
        build_type=str(row["build_type"]),
    )


def summarize_group(
    context: ComparisonContextKey,
    lock_mode: str,
    valid_rows: List[Dict[str, object]],
    failed_count: int,
) -> ConfigurationStats:
    """Compute rigorous repetition-level statistics for one comparable configuration."""
    if not valid_rows:
        raise ValueError("summarize_group requires at least one valid run")

    n = len(valid_rows)
    tputs = [float(r["throughput_ops_per_sec"]) for r in valid_rows]
    mops = [float(r["throughput_mops"]) for r in valid_rows]
    p50_us = [float(r["p50_ns"]) / 1000.0 for r in valid_rows]
    p95_us = [float(r["p95_ns"]) / 1000.0 for r in valid_rows]
    p99_us = [float(r["p99_ns"]) / 1000.0 for r in valid_rows]

    mean_tput = _mean(tputs)
    median_tput = _median(tputs)
    min_tput = min(tputs)
    max_tput = max(tputs)
    mean_mops = _mean(mops)

    if n >= 2:
        std_tput = _sample_stdev(tputs)
        std_mops = _sample_stdev(mops)
        se_mops = std_mops / math.sqrt(float(n))
        half_width = t_critical_95(n - 1) * se_mops
        ci_low = max(0.0, mean_mops - half_width)
        ci_high = mean_mops + half_width
        cv_pct = (std_tput / mean_tput * 100.0) if mean_tput > 0.0 else 0.0
        note = "t-CI assumes independent normal run means; small n caution (n < 5)" if n < 5 else "95% Student-t CI"
    else:
        std_tput = 0.0
        ci_low = None
        ci_high = None
        cv_pct = 0.0
        note = "Single repetition (n=1): variance and CI unavailable"

    if context.is_smoke_test == 1:
        note = f"SMOKE TEST; {note}"

    opt_rates: List[float] = []
    for r in valid_rows:
        att = int(r["optimistic_attempts"])
        aborts = int(r["optimistic_aborts"])
        if att > 0:
            opt_rates.append(float(aborts) / float(att))

    return ConfigurationStats(
        context=context,
        lock_mode=lock_mode,
        n_valid=n,
        n_failed=failed_count,
        mean_throughput_ops=mean_tput,
        median_throughput_ops=median_tput,
        std_throughput_ops=std_tput,
        min_throughput_ops=min_tput,
        max_throughput_ops=max_tput,
        cv_throughput_pct=cv_pct,
        mean_throughput_mops=mean_mops,
        ci95_low_mops=ci_low,
        ci95_high_mops=ci_high,
        mean_p50_us=_mean(p50_us),
        mean_p95_us=_mean(p95_us),
        mean_p99_us=_mean(p99_us),
        mean_optimistic_abort_rate=(_mean(opt_rates) if opt_rates else None),
        mean_avg_batch_size=_mean([float(r["avg_batch_size"]) for r in valid_rows]),
        total_smo_count=sum(int(r["smo_total"]) for r in valid_rows),
        mean_adaptive_transitions=_mean([float(r["adaptive_transitions"]) for r in valid_rows]),
        rel_throughput_vs_rw_pct=None,
        rel_p99_reduction_vs_rw_pct=None,
        statistical_note=note,
    )


def compute_all_statistics(
    valid_rows: Iterable[Dict[str, object]],
    failed_rows: Iterable[Dict[str, object]] = (),
) -> List[ConfigurationStats]:
    """Group runs by comparable context and compute summary stats + relative vs RW baseline."""
    grouped_valid: Dict[Tuple[ComparisonContextKey, str], List[Dict[str, object]]] = {}
    grouped_failed: Dict[Tuple[ComparisonContextKey, str], int] = {}

    for row in valid_rows:
        key = (context_of_row(row), str(row["lock_mode"]))
        grouped_valid.setdefault(key, []).append(row)

    for row in failed_rows:
        key = (context_of_row(row), str(row["lock_mode"]))
        grouped_failed[key] = grouped_failed.get(key, 0) + 1

    summaries: List[ConfigurationStats] = []
    by_context_mode: Dict[Tuple[ComparisonContextKey, str], ConfigurationStats] = {}

    for (ctx, mode), rows in sorted(
        grouped_valid.items(),
        key=lambda item: (
            item[0][0].is_smoke_test,
            item[0][0].workload,
            item[0][0].key_distribution,
            item[0][0].thread_count,
            item[0][1],
        ),
    ):
        stat = summarize_group(ctx, mode, rows, grouped_failed.get((ctx, mode), 0))
        summaries.append(stat)
        by_context_mode[(ctx, mode)] = stat

    # Compute relative improvements strictly against matching pessimistic_rw baseline.
    for stat in summaries:
        rw_base = by_context_mode.get((stat.context, "pessimistic_rw"))
        if rw_base is None:
            continue
        if rw_base.mean_throughput_ops > 0.0:
            stat.rel_throughput_vs_rw_pct = (
                (stat.mean_throughput_ops - rw_base.mean_throughput_ops) / rw_base.mean_throughput_ops * 100.0
            )
        if rw_base.mean_p99_us > 0.0:
            stat.rel_p99_reduction_vs_rw_pct = (
                (rw_base.mean_p99_us - stat.mean_p99_us) / rw_base.mean_p99_us * 100.0
            )

    return summaries
