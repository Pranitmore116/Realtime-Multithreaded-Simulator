# OpalLock-Bench Research Findings

Generated automatically from validated raw benchmark CSV measurements.

## Dataset & Run Overview

- **Raw CSV files analyzed:** 4
- **Valid completed runs:** 250
- **Failed/incomplete runs:** 0
- **Comparable configuration groups:** 50

## Per-Configuration Statistical Table

| Smoke | Workload | Dist | Threads | Lock Mode | n | Mean (Mops/s) | 95% t-CI (Mops/s) | CV (%) | P50 (us) | P99 (us) | vs RW Tput | vs RW P99 Red. | Note |
|---|---|---|---|---|---:|---:|---|---:|---:|---:|---:|---:|---|
| 0 | phase_shift | uniform | 4 | adaptive_extension | 5 | 4.4477 | [4.369, 4.527] | 1.43 | 0.60 | 4.28 | +142.50% | +88.25% | 95% Student-t CI |
| 0 | phase_shift | uniform | 4 | mcs_exclusive | 5 | 4.9792 | [4.858, 5.101] | 1.96 | 0.70 | 1.40 | +171.48% | +96.16% | 95% Student-t CI |
| 0 | phase_shift | uniform | 4 | opal_hybrid | 5 | 5.0145 | [4.921, 5.108] | 1.50 | 0.70 | 1.60 | +173.40% | +95.61% | 95% Student-t CI |
| 0 | phase_shift | uniform | 4 | optimistic_version | 5 | 3.8889 | [3.817, 3.961] | 1.50 | 0.60 | 17.70 | +112.03% | +51.43% | 95% Student-t CI |
| 0 | phase_shift | uniform | 4 | pessimistic_rw | 5 | 1.8341 | [1.655, 2.013] | 7.86 | 1.10 | 36.44 | +0.00% | +0.00% | 95% Student-t CI |
| 0 | workload_a | zipfian | 1 | adaptive_extension | 5 | 1.3828 | [1.101, 1.664] | 16.40 | 0.66 | 1.84 | -15.04% | -35.29% | 95% Student-t CI |
| 0 | workload_a | zipfian | 1 | mcs_exclusive | 5 | 1.7082 | [1.239, 2.177] | 22.10 | 0.54 | 1.42 | +4.95% | -4.41% | 95% Student-t CI |
| 0 | workload_a | zipfian | 1 | opal_hybrid | 5 | 1.2224 | [1.150, 1.295] | 4.79 | 0.70 | 2.10 | -24.89% | -54.41% | 95% Student-t CI |
| 0 | workload_a | zipfian | 1 | optimistic_version | 5 | 1.5062 | [0.982, 2.030] | 28.02 | 0.60 | 1.74 | -7.46% | -27.94% | 95% Student-t CI |
| 0 | workload_a | zipfian | 1 | pessimistic_rw | 5 | 1.6275 | [1.443, 1.812] | 9.14 | 0.60 | 1.36 | +0.00% | +0.00% | 95% Student-t CI |
| 0 | workload_a | zipfian | 2 | adaptive_extension | 5 | 3.0124 | [2.939, 3.085] | 1.95 | 0.70 | 1.42 | +74.39% | +73.11% | 95% Student-t CI |
| 0 | workload_a | zipfian | 2 | mcs_exclusive | 5 | 2.6107 | [1.994, 3.227] | 19.01 | 0.60 | 1.52 | +51.14% | +71.21% | 95% Student-t CI |
| 0 | workload_a | zipfian | 2 | opal_hybrid | 5 | 2.9389 | [2.603, 3.275] | 9.20 | 0.70 | 1.48 | +70.13% | +71.97% | 95% Student-t CI |
| 0 | workload_a | zipfian | 2 | optimistic_version | 5 | 2.2177 | [2.120, 2.316] | 3.56 | 0.80 | 3.02 | +28.38% | +42.80% | 95% Student-t CI |
| 0 | workload_a | zipfian | 2 | pessimistic_rw | 5 | 1.7274 | [1.380, 2.074] | 16.17 | 0.92 | 5.28 | +0.00% | +0.00% | 95% Student-t CI |
| 0 | workload_a | zipfian | 4 | adaptive_extension | 5 | 3.8375 | [3.755, 3.920] | 1.72 | 0.90 | 2.68 | +73.35% | +86.79% | 95% Student-t CI |
| 0 | workload_a | zipfian | 4 | mcs_exclusive | 5 | 5.5177 | [5.449, 5.586] | 1.00 | 0.60 | 1.32 | +149.25% | +93.49% | 95% Student-t CI |
| 0 | workload_a | zipfian | 4 | opal_hybrid | 5 | 4.0700 | [3.917, 4.223] | 3.04 | 0.90 | 1.80 | +83.86% | +91.12% | 95% Student-t CI |
| 0 | workload_a | zipfian | 4 | optimistic_version | 5 | 4.1462 | [4.090, 4.202] | 1.09 | 0.80 | 3.08 | +87.30% | +84.81% | 95% Student-t CI |
| 0 | workload_a | zipfian | 4 | pessimistic_rw | 5 | 2.2137 | [2.172, 2.255] | 1.50 | 1.10 | 20.28 | +0.00% | +0.00% | 95% Student-t CI |
| 0 | workload_b | zipfian | 1 | adaptive_extension | 5 | 2.4147 | [2.369, 2.460] | 1.51 | 0.40 | 1.02 | +51.06% | +22.73% | 95% Student-t CI |
| 0 | workload_b | zipfian | 1 | mcs_exclusive | 5 | 1.9054 | [1.656, 2.155] | 10.55 | 0.54 | 1.20 | +19.20% | +9.09% | 95% Student-t CI |
| 0 | workload_b | zipfian | 1 | opal_hybrid | 5 | 2.3276 | [1.975, 2.680] | 12.20 | 0.42 | 1.10 | +45.61% | +16.67% | 95% Student-t CI |
| 0 | workload_b | zipfian | 1 | optimistic_version | 5 | 2.2207 | [2.014, 2.428] | 7.51 | 0.42 | 1.18 | +38.93% | +10.61% | 95% Student-t CI |
| 0 | workload_b | zipfian | 1 | pessimistic_rw | 5 | 1.5985 | [1.377, 1.820] | 11.17 | 0.62 | 1.32 | +0.00% | +0.00% | 95% Student-t CI |
| 0 | workload_b | zipfian | 2 | adaptive_extension | 5 | 4.4972 | [4.439, 4.555] | 1.04 | 0.50 | 1.10 | +87.60% | +51.33% | 95% Student-t CI |
| 0 | workload_b | zipfian | 2 | mcs_exclusive | 5 | 3.7722 | [3.682, 3.862] | 1.93 | 0.50 | 1.14 | +57.35% | +49.56% | 95% Student-t CI |
| 0 | workload_b | zipfian | 2 | opal_hybrid | 5 | 4.5964 | [4.518, 4.675] | 1.37 | 0.42 | 1.10 | +91.74% | +51.33% | 95% Student-t CI |
| 0 | workload_b | zipfian | 2 | optimistic_version | 5 | 4.6186 | [4.542, 4.695] | 1.34 | 0.40 | 1.04 | +92.66% | +53.98% | 95% Student-t CI |
| 0 | workload_b | zipfian | 2 | pessimistic_rw | 5 | 2.3973 | [2.369, 2.426] | 0.95 | 0.80 | 2.26 | +0.00% | +0.00% | 95% Student-t CI |
| 0 | workload_b | zipfian | 4 | adaptive_extension | 5 | 6.6727 | [6.255, 7.091] | 5.04 | 0.60 | 1.32 | +147.57% | +69.16% | 95% Student-t CI |
| 0 | workload_b | zipfian | 4 | mcs_exclusive | 5 | 5.2986 | [4.997, 5.600] | 4.58 | 0.60 | 1.34 | +96.59% | +68.69% | 95% Student-t CI |
| 0 | workload_b | zipfian | 4 | opal_hybrid | 5 | 7.1532 | [7.045, 7.262] | 1.22 | 0.50 | 1.30 | +165.40% | +69.63% | 95% Student-t CI |
| 0 | workload_b | zipfian | 4 | optimistic_version | 5 | 7.2204 | [7.029, 7.412] | 2.13 | 0.50 | 1.18 | +167.89% | +72.43% | 95% Student-t CI |
| 0 | workload_b | zipfian | 4 | pessimistic_rw | 5 | 2.6953 | [2.407, 2.984] | 8.62 | 1.18 | 4.28 | +0.00% | +0.00% | 95% Student-t CI |
| 0 | workload_e | zipfian | 1 | adaptive_extension | 5 | 1.5344 | [1.472, 1.597] | 3.29 | 0.62 | 1.48 | +41.00% | +23.71% | 95% Student-t CI |
| 0 | workload_e | zipfian | 1 | mcs_exclusive | 5 | 1.2144 | [1.198, 1.231] | 1.09 | 0.80 | 1.66 | +11.59% | +14.43% | 95% Student-t CI |
| 0 | workload_e | zipfian | 1 | opal_hybrid | 5 | 1.5562 | [1.528, 1.584] | 1.44 | 0.60 | 1.46 | +42.99% | +24.74% | 95% Student-t CI |
| 0 | workload_e | zipfian | 1 | optimistic_version | 5 | 1.5810 | [1.566, 1.596] | 0.76 | 0.60 | 1.40 | +45.28% | +27.84% | 95% Student-t CI |
| 0 | workload_e | zipfian | 1 | pessimistic_rw | 5 | 1.0883 | [0.961, 1.216] | 9.43 | 0.84 | 1.94 | +0.00% | +0.00% | 95% Student-t CI |
| 0 | workload_e | zipfian | 2 | adaptive_extension | 5 | 2.6977 | [2.648, 2.747] | 1.48 | 0.70 | 1.64 | +42.25% | +29.91% | 95% Student-t CI |
| 0 | workload_e | zipfian | 2 | mcs_exclusive | 5 | 2.0336 | [1.996, 2.072] | 1.50 | 0.90 | 1.98 | +7.23% | +15.38% | 95% Student-t CI |
| 0 | workload_e | zipfian | 2 | opal_hybrid | 5 | 2.7358 | [2.709, 2.762] | 0.78 | 0.70 | 1.60 | +44.26% | +31.62% | 95% Student-t CI |
| 0 | workload_e | zipfian | 2 | optimistic_version | 5 | 2.6855 | [2.586, 2.785] | 3.00 | 0.70 | 1.64 | +41.61% | +29.91% | 95% Student-t CI |
| 0 | workload_e | zipfian | 2 | pessimistic_rw | 5 | 1.8965 | [1.860, 1.933] | 1.55 | 1.00 | 2.34 | +0.00% | +0.00% | 95% Student-t CI |
| 0 | workload_e | zipfian | 4 | adaptive_extension | 5 | 3.7121 | [3.674, 3.751] | 0.84 | 1.00 | 2.00 | +60.95% | +60.00% | 95% Student-t CI |
| 0 | workload_e | zipfian | 4 | mcs_exclusive | 5 | 2.5875 | [2.501, 2.674] | 2.69 | 1.40 | 2.40 | +12.19% | +52.00% | 95% Student-t CI |
| 0 | workload_e | zipfian | 4 | opal_hybrid | 5 | 3.7215 | [3.695, 3.748] | 0.57 | 1.00 | 2.00 | +61.36% | +60.00% | 95% Student-t CI |
| 0 | workload_e | zipfian | 4 | optimistic_version | 5 | 3.5593 | [3.256, 3.863] | 6.87 | 1.06 | 2.10 | +54.33% | +58.00% | 95% Student-t CI |
| 0 | workload_e | zipfian | 4 | pessimistic_rw | 5 | 2.3064 | [2.276, 2.337] | 1.07 | 1.50 | 5.00 | +0.00% | +0.00% | 95% Student-t CI |

## Structured Analysis Across Research Dimensions

### 1. Throughput Scalability
- **Threads=1:** Highest measured mean throughput was `adaptive_extension` on `workload_b/zipfian` at `2.4147 Mops/s` (n=5).
- **Threads=2:** Highest measured mean throughput was `optimistic_version` on `workload_b/zipfian` at `4.6186 Mops/s` (n=5).
- **Threads=4:** Highest measured mean throughput was `optimistic_version` on `workload_b/zipfian` at `7.2204 Mops/s` (n=5).

### 2. Read-Heavy Workload Behavior (`workload_b`)
- `adaptive_extension` (t=1, zipfian, n=5): mean `2.4147 Mops/s`, +51.06% vs `pessimistic_rw`, P99 `1.02 us`.
- `mcs_exclusive` (t=1, zipfian, n=5): mean `1.9054 Mops/s`, +19.20% vs `pessimistic_rw`, P99 `1.20 us`.
- `opal_hybrid` (t=1, zipfian, n=5): mean `2.3276 Mops/s`, +45.61% vs `pessimistic_rw`, P99 `1.10 us`.
- `optimistic_version` (t=1, zipfian, n=5): mean `2.2207 Mops/s`, +38.93% vs `pessimistic_rw`, P99 `1.18 us`.
- `pessimistic_rw` (t=1, zipfian, n=5): mean `1.5985 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `1.32 us`.
- `adaptive_extension` (t=2, zipfian, n=5): mean `4.4972 Mops/s`, +87.60% vs `pessimistic_rw`, P99 `1.10 us`.
- `mcs_exclusive` (t=2, zipfian, n=5): mean `3.7722 Mops/s`, +57.35% vs `pessimistic_rw`, P99 `1.14 us`.
- `opal_hybrid` (t=2, zipfian, n=5): mean `4.5964 Mops/s`, +91.74% vs `pessimistic_rw`, P99 `1.10 us`.
- `optimistic_version` (t=2, zipfian, n=5): mean `4.6186 Mops/s`, +92.66% vs `pessimistic_rw`, P99 `1.04 us`.
- `pessimistic_rw` (t=2, zipfian, n=5): mean `2.3973 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `2.26 us`.
- `adaptive_extension` (t=4, zipfian, n=5): mean `6.6727 Mops/s`, +147.57% vs `pessimistic_rw`, P99 `1.32 us`.
- `mcs_exclusive` (t=4, zipfian, n=5): mean `5.2986 Mops/s`, +96.59% vs `pessimistic_rw`, P99 `1.34 us`.
- `opal_hybrid` (t=4, zipfian, n=5): mean `7.1532 Mops/s`, +165.40% vs `pessimistic_rw`, P99 `1.30 us`.
- `optimistic_version` (t=4, zipfian, n=5): mean `7.2204 Mops/s`, +167.89% vs `pessimistic_rw`, P99 `1.18 us`.
- `pessimistic_rw` (t=4, zipfian, n=5): mean `2.6953 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `4.28 us`.

### 3. Update-Heavy Workload Behavior (`workload_a`)
- `adaptive_extension` (t=1, zipfian, n=5): mean `1.3828 Mops/s`, -15.04% vs `pessimistic_rw`, P99 `1.84 us`.
- `mcs_exclusive` (t=1, zipfian, n=5): mean `1.7082 Mops/s`, +4.95% vs `pessimistic_rw`, P99 `1.42 us`.
- `opal_hybrid` (t=1, zipfian, n=5): mean `1.2224 Mops/s`, -24.89% vs `pessimistic_rw`, P99 `2.10 us`.
- `optimistic_version` (t=1, zipfian, n=5): mean `1.5062 Mops/s`, -7.46% vs `pessimistic_rw`, P99 `1.74 us`.
- `pessimistic_rw` (t=1, zipfian, n=5): mean `1.6275 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `1.36 us`.
- `adaptive_extension` (t=2, zipfian, n=5): mean `3.0124 Mops/s`, +74.39% vs `pessimistic_rw`, P99 `1.42 us`.
- `mcs_exclusive` (t=2, zipfian, n=5): mean `2.6107 Mops/s`, +51.14% vs `pessimistic_rw`, P99 `1.52 us`.
- `opal_hybrid` (t=2, zipfian, n=5): mean `2.9389 Mops/s`, +70.13% vs `pessimistic_rw`, P99 `1.48 us`.
- `optimistic_version` (t=2, zipfian, n=5): mean `2.2177 Mops/s`, +28.38% vs `pessimistic_rw`, P99 `3.02 us`.
- `pessimistic_rw` (t=2, zipfian, n=5): mean `1.7274 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `5.28 us`.
- `adaptive_extension` (t=4, zipfian, n=5): mean `3.8375 Mops/s`, +73.35% vs `pessimistic_rw`, P99 `2.68 us`.
- `mcs_exclusive` (t=4, zipfian, n=5): mean `5.5177 Mops/s`, +149.25% vs `pessimistic_rw`, P99 `1.32 us`.
- `opal_hybrid` (t=4, zipfian, n=5): mean `4.0700 Mops/s`, +83.86% vs `pessimistic_rw`, P99 `1.80 us`.
- `optimistic_version` (t=4, zipfian, n=5): mean `4.1462 Mops/s`, +87.30% vs `pessimistic_rw`, P99 `3.08 us`.
- `pessimistic_rw` (t=4, zipfian, n=5): mean `2.2137 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `20.28 us`.

### 4. Scan-Heavy Workload Behavior (`workload_e`)
- `adaptive_extension` (t=1, zipfian, n=5): mean `1.5344 Mops/s`, +41.00% vs `pessimistic_rw`, P99 `1.48 us`.
- `mcs_exclusive` (t=1, zipfian, n=5): mean `1.2144 Mops/s`, +11.59% vs `pessimistic_rw`, P99 `1.66 us`.
- `opal_hybrid` (t=1, zipfian, n=5): mean `1.5562 Mops/s`, +42.99% vs `pessimistic_rw`, P99 `1.46 us`.
- `optimistic_version` (t=1, zipfian, n=5): mean `1.5810 Mops/s`, +45.28% vs `pessimistic_rw`, P99 `1.40 us`.
- `pessimistic_rw` (t=1, zipfian, n=5): mean `1.0883 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `1.94 us`.
- `adaptive_extension` (t=2, zipfian, n=5): mean `2.6977 Mops/s`, +42.25% vs `pessimistic_rw`, P99 `1.64 us`.
- `mcs_exclusive` (t=2, zipfian, n=5): mean `2.0336 Mops/s`, +7.23% vs `pessimistic_rw`, P99 `1.98 us`.
- `opal_hybrid` (t=2, zipfian, n=5): mean `2.7358 Mops/s`, +44.26% vs `pessimistic_rw`, P99 `1.60 us`.
- `optimistic_version` (t=2, zipfian, n=5): mean `2.6855 Mops/s`, +41.61% vs `pessimistic_rw`, P99 `1.64 us`.
- `pessimistic_rw` (t=2, zipfian, n=5): mean `1.8965 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `2.34 us`.
- `adaptive_extension` (t=4, zipfian, n=5): mean `3.7121 Mops/s`, +60.95% vs `pessimistic_rw`, P99 `2.00 us`.
- `mcs_exclusive` (t=4, zipfian, n=5): mean `2.5875 Mops/s`, +12.19% vs `pessimistic_rw`, P99 `2.40 us`.
- `opal_hybrid` (t=4, zipfian, n=5): mean `3.7215 Mops/s`, +61.36% vs `pessimistic_rw`, P99 `2.00 us`.
- `optimistic_version` (t=4, zipfian, n=5): mean `3.5593 Mops/s`, +54.33% vs `pessimistic_rw`, P99 `2.10 us`.
- `pessimistic_rw` (t=4, zipfian, n=5): mean `2.3064 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `5.00 us`.

### 5. Tail Latency (`P50`, `P95`, `P99`)
- `phase_shift` | `adaptive_extension` | t=4: P50=`0.60 us`, P95=`1.46 us`, P99=`4.28 us`.
- `phase_shift` | `mcs_exclusive` | t=4: P50=`0.70 us`, P95=`1.04 us`, P99=`1.40 us`.
- `phase_shift` | `opal_hybrid` | t=4: P50=`0.70 us`, P95=`1.30 us`, P99=`1.60 us`.
- `phase_shift` | `optimistic_version` | t=4: P50=`0.60 us`, P95=`1.24 us`, P99=`17.70 us`.
- `phase_shift` | `pessimistic_rw` | t=4: P50=`1.10 us`, P95=`3.02 us`, P99=`36.44 us`.
- `workload_a` | `adaptive_extension` | t=1: P50=`0.66 us`, P95=`1.38 us`, P99=`1.84 us`.
- `workload_a` | `mcs_exclusive` | t=1: P50=`0.54 us`, P95=`1.12 us`, P99=`1.42 us`.
- `workload_a` | `opal_hybrid` | t=1: P50=`0.70 us`, P95=`1.64 us`, P99=`2.10 us`.
- `workload_a` | `optimistic_version` | t=1: P50=`0.60 us`, P95=`1.22 us`, P99=`1.74 us`.
- `workload_a` | `pessimistic_rw` | t=1: P50=`0.60 us`, P95=`1.02 us`, P99=`1.36 us`.
- `workload_a` | `adaptive_extension` | t=2: P50=`0.70 us`, P95=`1.14 us`, P99=`1.42 us`.
- `workload_a` | `mcs_exclusive` | t=2: P50=`0.60 us`, P95=`1.20 us`, P99=`1.52 us`.
- `workload_a` | `opal_hybrid` | t=2: P50=`0.70 us`, P95=`1.16 us`, P99=`1.48 us`.
- `workload_a` | `optimistic_version` | t=2: P50=`0.80 us`, P95=`1.82 us`, P99=`3.02 us`.
- `workload_a` | `pessimistic_rw` | t=2: P50=`0.92 us`, P95=`2.04 us`, P99=`5.28 us`.
- `workload_a` | `adaptive_extension` | t=4: P50=`0.90 us`, P95=`1.60 us`, P99=`2.68 us`.
- `workload_a` | `mcs_exclusive` | t=4: P50=`0.60 us`, P95=`1.00 us`, P99=`1.32 us`.
- `workload_a` | `opal_hybrid` | t=4: P50=`0.90 us`, P95=`1.50 us`, P99=`1.80 us`.
- `workload_a` | `optimistic_version` | t=4: P50=`0.80 us`, P95=`1.90 us`, P99=`3.08 us`.
- `workload_a` | `pessimistic_rw` | t=4: P50=`1.10 us`, P95=`3.18 us`, P99=`20.28 us`.
- `workload_b` | `adaptive_extension` | t=1: P50=`0.40 us`, P95=`0.80 us`, P99=`1.02 us`.
- `workload_b` | `mcs_exclusive` | t=1: P50=`0.54 us`, P95=`0.94 us`, P99=`1.20 us`.
- `workload_b` | `opal_hybrid` | t=1: P50=`0.42 us`, P95=`0.86 us`, P99=`1.10 us`.
- `workload_b` | `optimistic_version` | t=1: P50=`0.42 us`, P95=`0.86 us`, P99=`1.18 us`.
- `workload_b` | `pessimistic_rw` | t=1: P50=`0.62 us`, P95=`1.04 us`, P99=`1.32 us`.
- `workload_b` | `adaptive_extension` | t=2: P50=`0.50 us`, P95=`0.86 us`, P99=`1.10 us`.
- `workload_b` | `mcs_exclusive` | t=2: P50=`0.50 us`, P95=`0.90 us`, P99=`1.14 us`.
- `workload_b` | `opal_hybrid` | t=2: P50=`0.42 us`, P95=`0.84 us`, P99=`1.10 us`.
- `workload_b` | `optimistic_version` | t=2: P50=`0.40 us`, P95=`0.80 us`, P99=`1.04 us`.
- `workload_b` | `pessimistic_rw` | t=2: P50=`0.80 us`, P95=`1.24 us`, P99=`2.26 us`.
- `workload_b` | `adaptive_extension` | t=4: P50=`0.60 us`, P95=`1.02 us`, P99=`1.32 us`.
- `workload_b` | `mcs_exclusive` | t=4: P50=`0.60 us`, P95=`1.00 us`, P99=`1.34 us`.
- `workload_b` | `opal_hybrid` | t=4: P50=`0.50 us`, P95=`1.04 us`, P99=`1.30 us`.
- `workload_b` | `optimistic_version` | t=4: P50=`0.50 us`, P95=`0.92 us`, P99=`1.18 us`.
- `workload_b` | `pessimistic_rw` | t=4: P50=`1.18 us`, P95=`1.88 us`, P99=`4.28 us`.
- `workload_e` | `adaptive_extension` | t=1: P50=`0.62 us`, P95=`1.12 us`, P99=`1.48 us`.
- `workload_e` | `mcs_exclusive` | t=1: P50=`0.80 us`, P95=`1.30 us`, P99=`1.66 us`.
- `workload_e` | `opal_hybrid` | t=1: P50=`0.60 us`, P95=`1.10 us`, P99=`1.46 us`.
- `workload_e` | `optimistic_version` | t=1: P50=`0.60 us`, P95=`1.10 us`, P99=`1.40 us`.
- `workload_e` | `pessimistic_rw` | t=1: P50=`0.84 us`, P95=`1.52 us`, P99=`1.94 us`.
- `workload_e` | `adaptive_extension` | t=2: P50=`0.70 us`, P95=`1.30 us`, P99=`1.64 us`.
- `workload_e` | `mcs_exclusive` | t=2: P50=`0.90 us`, P95=`1.60 us`, P99=`1.98 us`.
- `workload_e` | `opal_hybrid` | t=2: P50=`0.70 us`, P95=`1.30 us`, P99=`1.60 us`.
- `workload_e` | `optimistic_version` | t=2: P50=`0.70 us`, P95=`1.30 us`, P99=`1.64 us`.
- `workload_e` | `pessimistic_rw` | t=2: P50=`1.00 us`, P95=`1.60 us`, P99=`2.34 us`.
- `workload_e` | `adaptive_extension` | t=4: P50=`1.00 us`, P95=`1.54 us`, P99=`2.00 us`.
- `workload_e` | `mcs_exclusive` | t=4: P50=`1.40 us`, P95=`1.90 us`, P99=`2.40 us`.
- `workload_e` | `opal_hybrid` | t=4: P50=`1.00 us`, P95=`1.50 us`, P99=`2.00 us`.
- `workload_e` | `optimistic_version` | t=4: P50=`1.06 us`, P95=`1.64 us`, P99=`2.10 us`.
- `workload_e` | `pessimistic_rw` | t=4: P50=`1.50 us`, P95=`2.24 us`, P99=`5.00 us`.

### 6. MCS Locking Behavior (`mcs_exclusive`)
- `phase_shift` (t=4): `4.9792 Mops/s`, P99=`1.40 us` (exclusive per-partition queue synchronization).
- `workload_a` (t=1): `1.7082 Mops/s`, P99=`1.42 us` (exclusive per-partition queue synchronization).
- `workload_a` (t=2): `2.6107 Mops/s`, P99=`1.52 us` (exclusive per-partition queue synchronization).
- `workload_a` (t=4): `5.5177 Mops/s`, P99=`1.32 us` (exclusive per-partition queue synchronization).
- `workload_b` (t=1): `1.9054 Mops/s`, P99=`1.20 us` (exclusive per-partition queue synchronization).
- `workload_b` (t=2): `3.7722 Mops/s`, P99=`1.14 us` (exclusive per-partition queue synchronization).
- `workload_b` (t=4): `5.2986 Mops/s`, P99=`1.34 us` (exclusive per-partition queue synchronization).
- `workload_e` (t=1): `1.2144 Mops/s`, P99=`1.66 us` (exclusive per-partition queue synchronization).
- `workload_e` (t=2): `2.0336 Mops/s`, P99=`1.98 us` (exclusive per-partition queue synchronization).
- `workload_e` (t=4): `2.5875 Mops/s`, P99=`2.40 us` (exclusive per-partition queue synchronization).

### 7. Optimistic Read Success and Abort Behavior
- `phase_shift` | `adaptive_extension` | t=4: mean optimistic abort rate = `6.74%`.
- `phase_shift` | `opal_hybrid` | t=4: mean optimistic abort rate = `8.70%`.
- `phase_shift` | `optimistic_version` | t=4: mean optimistic abort rate = `6.54%`.
- `workload_a` | `adaptive_extension` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_a` | `opal_hybrid` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_a` | `optimistic_version` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_a` | `adaptive_extension` | t=2: mean optimistic abort rate = `6.70%`.
- `workload_a` | `opal_hybrid` | t=2: mean optimistic abort rate = `7.29%`.
- `workload_a` | `optimistic_version` | t=2: mean optimistic abort rate = `9.83%`.
- `workload_a` | `adaptive_extension` | t=4: mean optimistic abort rate = `15.63%`.
- `workload_a` | `opal_hybrid` | t=4: mean optimistic abort rate = `17.97%`.
- `workload_a` | `optimistic_version` | t=4: mean optimistic abort rate = `22.00%`.
- `workload_b` | `adaptive_extension` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_b` | `opal_hybrid` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_b` | `optimistic_version` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_b` | `adaptive_extension` | t=2: mean optimistic abort rate = `1.04%`.
- `workload_b` | `opal_hybrid` | t=2: mean optimistic abort rate = `1.05%`.
- `workload_b` | `optimistic_version` | t=2: mean optimistic abort rate = `1.38%`.
- `workload_b` | `adaptive_extension` | t=4: mean optimistic abort rate = `3.10%`.
- `workload_b` | `opal_hybrid` | t=4: mean optimistic abort rate = `3.23%`.
- `workload_b` | `optimistic_version` | t=4: mean optimistic abort rate = `3.97%`.
- `workload_e` | `adaptive_extension` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_e` | `opal_hybrid` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_e` | `optimistic_version` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_e` | `adaptive_extension` | t=2: mean optimistic abort rate = `0.54%`.
- `workload_e` | `opal_hybrid` | t=2: mean optimistic abort rate = `0.55%`.
- `workload_e` | `optimistic_version` | t=2: mean optimistic abort rate = `0.73%`.
- `workload_e` | `adaptive_extension` | t=4: mean optimistic abort rate = `1.71%`.
- `workload_e` | `opal_hybrid` | t=4: mean optimistic abort rate = `1.92%`.
- `workload_e` | `optimistic_version` | t=4: mean optimistic abort rate = `2.55%`.

### 8. Update Batching Effectiveness
- `phase_shift` | `adaptive_extension` | t=4: mean batch size = `2.25` updates/batch.
- `phase_shift` | `opal_hybrid` | t=4: mean batch size = `2.36` updates/batch.
- `workload_a` | `adaptive_extension` | t=1: mean batch size = `1.00` updates/batch.
- `workload_a` | `opal_hybrid` | t=1: mean batch size = `1.00` updates/batch.
- `workload_a` | `adaptive_extension` | t=2: mean batch size = `1.02` updates/batch.
- `workload_a` | `opal_hybrid` | t=2: mean batch size = `1.02` updates/batch.
- `workload_a` | `adaptive_extension` | t=4: mean batch size = `1.06` updates/batch.
- `workload_a` | `opal_hybrid` | t=4: mean batch size = `1.06` updates/batch.
- `workload_b` | `adaptive_extension` | t=1: mean batch size = `1.00` updates/batch.
- `workload_b` | `opal_hybrid` | t=1: mean batch size = `1.00` updates/batch.
- `workload_b` | `adaptive_extension` | t=2: mean batch size = `1.00` updates/batch.
- `workload_b` | `opal_hybrid` | t=2: mean batch size = `1.00` updates/batch.
- `workload_b` | `adaptive_extension` | t=4: mean batch size = `1.01` updates/batch.
- `workload_b` | `opal_hybrid` | t=4: mean batch size = `1.01` updates/batch.
- `workload_e` | `adaptive_extension` | t=1: mean batch size = `0.00` updates/batch.
- `workload_e` | `opal_hybrid` | t=1: mean batch size = `0.00` updates/batch.
- `workload_e` | `adaptive_extension` | t=2: mean batch size = `0.00` updates/batch.
- `workload_e` | `opal_hybrid` | t=2: mean batch size = `0.00` updates/batch.
- `workload_e` | `adaptive_extension` | t=4: mean batch size = `0.00` updates/batch.
- `workload_e` | `opal_hybrid` | t=4: mean batch size = `0.00` updates/batch.

### 9. Structural Modification Overhead
- `workload_e` | `adaptive_extension` | t=1: `37140` total splits across 5 run(s).
- `workload_e` | `mcs_exclusive` | t=1: `29441` total splits across 5 run(s).
- `workload_e` | `opal_hybrid` | t=1: `37644` total splits across 5 run(s).
- `workload_e` | `optimistic_version` | t=1: `38241` total splits across 5 run(s).
- `workload_e` | `pessimistic_rw` | t=1: `26309` total splits across 5 run(s).
- `workload_e` | `adaptive_extension` | t=2: `65005` total splits across 5 run(s).
- `workload_e` | `mcs_exclusive` | t=2: `48959` total splits across 5 run(s).
- `workload_e` | `opal_hybrid` | t=2: `65774` total splits across 5 run(s).
- `workload_e` | `optimistic_version` | t=2: `64564` total splits across 5 run(s).
- `workload_e` | `pessimistic_rw` | t=2: `45584` total splits across 5 run(s).
- `workload_e` | `adaptive_extension` | t=4: `89165` total splits across 5 run(s).
- `workload_e` | `mcs_exclusive` | t=4: `61983` total splits across 5 run(s).
- `workload_e` | `opal_hybrid` | t=4: `89239` total splits across 5 run(s).
- `workload_e` | `optimistic_version` | t=4: `85279` total splits across 5 run(s).
- `workload_e` | `pessimistic_rw` | t=4: `55283` total splits across 5 run(s).

### 10. Adaptive Phase-Controller Behavior (`adaptive_extension`)
- `phase_shift` (t=4): mean state transitions = `2.00`.
- `workload_a` (t=1): mean state transitions = `1.00`.
- `workload_a` (t=2): mean state transitions = `1.00`.
- `workload_a` (t=4): mean state transitions = `10.00`.
- `workload_b` (t=1): mean state transitions = `0.00`.
- `workload_b` (t=2): mean state transitions = `0.00`.
- `workload_b` (t=4): mean state transitions = `0.00`.
- `workload_e` (t=1): mean state transitions = `0.00`.
- `workload_e` (t=2): mean state transitions = `0.00`.
- `workload_e` (t=4): mean state transitions = `6.60`.

### Methodological Caveat

- Statistical comparisons treat each independent repetition (`n_valid`) as one experimental unit. Where `n_valid < 5` or `is_smoke_test == 1`, findings are exploratory and cannot support generalizable significance claims.
