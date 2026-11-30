# OpalLock-Bench Research Findings

Generated automatically from validated raw benchmark CSV measurements.

## Dataset & Run Overview

- **Raw CSV files analyzed:** 9
- **Valid completed runs:** 167
- **Failed/incomplete runs:** 0
- **Comparable configuration groups:** 59

## Per-Configuration Statistical Table

| Smoke | Workload | Dist | Threads | Lock Mode | n | Mean (Mops/s) | 95% t-CI (Mops/s) | CV (%) | P50 (us) | P99 (us) | vs RW Tput | vs RW P99 Red. | Note |
|---|---|---|---|---|---:|---:|---|---:|---:|---:|---:|---:|---|
| 0 | phase_shift | uniform | 2 | adaptive_extension | 3 | 2.6792 | [2.405, 2.954] | 4.12 | 0.70 | 2.17 | unavailable | unavailable | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | phase_shift | uniform | 4 | adaptive_extension | 3 | 3.7306 | [2.824, 4.638] | 9.79 | 0.67 | 4.77 | unavailable | unavailable | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | uniform | 1 | pessimistic_rw | 4 | 1.5072 | [1.257, 1.757] | 10.42 | 0.60 | 1.48 | +0.00% | +0.00% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 1 | adaptive_extension | 3 | 1.9156 | [1.802, 2.029] | 2.39 | 0.53 | 1.17 | +22.57% | +16.67% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 1 | mcs_exclusive | 3 | 2.2376 | [2.200, 2.276] | 0.68 | 0.50 | 1.00 | +43.17% | +28.57% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 1 | opal_hybrid | 3 | 1.8959 | [1.648, 2.144] | 5.26 | 0.53 | 1.20 | +21.31% | +14.29% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 1 | optimistic_version | 3 | 2.0610 | [1.684, 2.438] | 7.37 | 0.50 | 1.10 | +31.87% | +21.43% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 1 | pessimistic_rw | 3 | 1.5629 | [1.133, 1.993] | 11.08 | 0.63 | 1.40 | +0.00% | +0.00% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 2 | adaptive_extension | 3 | 2.9871 | [2.833, 3.142] | 2.08 | 0.70 | 1.57 | +35.51% | +53.92% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 2 | mcs_exclusive | 3 | 3.3824 | [2.057, 4.708] | 15.77 | 0.53 | 1.33 | +53.44% | +60.78% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 2 | opal_hybrid | 3 | 2.3678 | [2.100, 2.636] | 4.56 | 0.77 | 2.30 | +7.41% | +32.35% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 2 | optimistic_version | 3 | 3.1000 | [2.809, 3.391] | 3.78 | 0.60 | 2.20 | +40.63% | +35.29% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 2 | pessimistic_rw | 3 | 2.2044 | [1.940, 2.469] | 4.82 | 0.80 | 3.40 | +0.00% | +0.00% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 4 | adaptive_extension | 3 | 3.6783 | [3.376, 3.980] | 3.30 | 0.90 | 2.90 | +62.47% | +84.68% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 4 | mcs_exclusive | 3 | 4.9743 | [2.679, 7.269] | 18.57 | 0.60 | 1.33 | +119.71% | +92.96% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 4 | opal_hybrid | 3 | 3.5838 | [2.773, 4.395] | 9.11 | 0.90 | 1.83 | +58.29% | +90.32% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 4 | optimistic_version | 3 | 3.4832 | [1.476, 5.490] | 23.19 | 0.80 | 3.13 | +53.85% | +83.45% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_a | zipfian | 4 | pessimistic_rw | 3 | 2.2640 | [2.055, 2.473] | 3.72 | 1.10 | 18.93 | +0.00% | +0.00% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 1 | adaptive_extension | 3 | 1.6014 | [1.560, 1.642] | 1.03 | 0.60 | 1.80 | +52.33% | +19.40% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 1 | mcs_exclusive | 3 | 1.8101 | [0.680, 2.940] | 25.13 | 0.53 | 1.47 | +72.18% | +34.33% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 1 | opal_hybrid | 3 | 2.0214 | [1.056, 2.987] | 19.23 | 0.47 | 1.33 | +92.28% | +40.30% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 1 | optimistic_version | 3 | 1.5990 | [1.149, 2.049] | 11.34 | 0.53 | 1.57 | +52.10% | +29.85% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 1 | pessimistic_rw | 3 | 1.0513 | [0.801, 1.302] | 9.59 | 0.77 | 2.23 | +0.00% | +0.00% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 2 | adaptive_extension | 3 | 1.8874 | [1.064, 2.710] | 17.55 | 0.70 | 1.70 | +4.47% | +44.57% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 2 | mcs_exclusive | 3 | 3.0794 | [1.985, 4.174] | 14.31 | 0.57 | 1.57 | +70.44% | +48.91% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 2 | opal_hybrid | 3 | 1.7388 | [0.000, 4.314] | 59.63 | 0.63 | 1.93 | -3.76% | +36.96% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 2 | optimistic_version | 3 | 3.4815 | [2.546, 4.417] | 10.81 | 0.53 | 1.43 | +92.70% | +53.26% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 2 | pessimistic_rw | 3 | 1.8067 | [0.615, 2.999] | 26.56 | 0.90 | 3.07 | +0.00% | +0.00% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 4 | adaptive_extension | 3 | 2.3130 | [0.282, 4.344] | 35.34 | 0.60 | 1.67 | +36.56% | +65.28% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 4 | mcs_exclusive | 3 | 0.2502 | [0.029, 0.471] | 35.58 | 0.80 | 193.30 | -85.23% | -3927.08% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 4 | opal_hybrid | 3 | 2.7515 | [0.106, 5.397] | 38.71 | 0.60 | 1.53 | +62.46% | +68.06% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 4 | optimistic_version | 3 | 3.3859 | [0.000, 7.141] | 44.64 | 0.60 | 1.43 | +99.92% | +70.14% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_b | zipfian | 4 | pessimistic_rw | 3 | 1.6937 | [1.349, 2.038] | 8.19 | 1.10 | 4.80 | +0.00% | +0.00% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 1 | adaptive_extension | 3 | 0.7988 | [0.592, 1.006] | 10.42 | 1.00 | 3.43 | +18.87% | -21.18% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 1 | mcs_exclusive | 3 | 0.7955 | [0.661, 0.930] | 6.78 | 1.13 | 2.60 | +18.39% | +8.24% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 1 | opal_hybrid | 3 | 0.9503 | [0.362, 1.538] | 24.91 | 0.83 | 2.43 | +41.42% | +14.12% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 1 | optimistic_version | 3 | 1.1091 | [0.997, 1.222] | 4.09 | 0.80 | 2.00 | +65.05% | +29.41% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 1 | pessimistic_rw | 3 | 0.6719 | [0.499, 0.845] | 10.35 | 1.37 | 2.83 | +0.00% | +0.00% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 2 | adaptive_extension | 3 | 1.4995 | [1.367, 1.632] | 3.56 | 1.10 | 2.43 | +33.11% | +35.96% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 2 | mcs_exclusive | 3 | 0.6005 | [0.000, 1.588] | 66.19 | 1.47 | 4.37 | -46.69% | -14.91% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 2 | opal_hybrid | 3 | 1.5584 | [1.263, 1.854] | 7.64 | 1.10 | 2.23 | +38.33% | +41.23% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 2 | optimistic_version | 3 | 1.3024 | [0.523, 2.082] | 24.09 | 1.00 | 2.93 | +15.60% | +22.81% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 2 | pessimistic_rw | 3 | 1.1266 | [0.020, 2.233] | 39.54 | 1.37 | 3.80 | +0.00% | +0.00% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 4 | adaptive_extension | 3 | 1.6076 | [0.778, 2.437] | 20.78 | 1.07 | 2.53 | +15.64% | +56.82% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 4 | mcs_exclusive | 3 | 0.0582 | [0.020, 0.096] | 26.41 | 1.40 | 1370.73 | -95.81% | -23264.77% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 4 | opal_hybrid | 3 | 2.2940 | [0.000, 5.040] | 48.19 | 1.07 | 2.43 | +65.02% | +58.52% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 4 | optimistic_version | 3 | 1.7558 | [1.363, 2.148] | 9.00 | 1.00 | 2.20 | +26.30% | +62.50% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 0 | workload_e | zipfian | 4 | pessimistic_rw | 3 | 1.3901 | [1.371, 1.409] | 0.54 | 1.53 | 5.87 | +0.00% | +0.00% | t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | phase_shift | uniform | 2 | adaptive_extension | 2 | 5.7247 | [1.363, 10.087] | 8.48 | 0.25 | 1.30 | unavailable | unavailable | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | workload_a | zipfian | 1 | adaptive_extension | 2 | 2.3969 | [0.000, 4.830] | 11.29 | 0.45 | 1.10 | +1.68% | -22.22% | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | workload_a | zipfian | 1 | mcs_exclusive | 2 | 2.8604 | [0.590, 5.131] | 8.83 | 0.30 | 0.65 | +21.34% | +27.78% | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | workload_a | zipfian | 1 | opal_hybrid | 2 | 2.2101 | [0.000, 4.802] | 13.05 | 0.45 | 1.15 | -6.25% | -27.78% | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | workload_a | zipfian | 1 | optimistic_version | 2 | 2.9613 | [2.562, 3.361] | 1.50 | 0.30 | 0.80 | +25.62% | +11.11% | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | workload_a | zipfian | 1 | pessimistic_rw | 2 | 2.3574 | [1.568, 3.146] | 3.72 | 0.40 | 0.90 | +0.00% | +0.00% | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | workload_a | zipfian | 2 | adaptive_extension | 2 | 3.4832 | [0.000, 8.785] | 16.94 | 0.55 | 1.55 | +41.68% | +47.46% | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | workload_a | zipfian | 2 | mcs_exclusive | 2 | 4.7253 | [0.790, 8.660] | 9.27 | 0.40 | 0.85 | +92.20% | +71.19% | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | workload_a | zipfian | 2 | opal_hybrid | 2 | 3.3693 | [0.000, 7.647] | 14.13 | 0.55 | 1.50 | +37.05% | +49.15% | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | workload_a | zipfian | 2 | optimistic_version | 2 | 3.6516 | [0.000, 10.335] | 20.37 | 0.50 | 2.10 | +48.53% | +28.81% | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |
| 1 | workload_a | zipfian | 2 | pessimistic_rw | 2 | 2.4585 | [0.189, 4.729] | 10.28 | 0.70 | 2.95 | +0.00% | +0.00% | SMOKE TEST; t-CI assumes independent normal run means; small n caution (n < 5) |

## Structured Analysis Across Research Dimensions

### 1. Throughput Scalability
- **Threads=1:** Highest measured mean throughput was `optimistic_version` on `workload_a/zipfian` at `2.9613 Mops/s` (n=2).
- **Threads=2:** Highest measured mean throughput was `adaptive_extension` on `phase_shift/uniform` at `5.7247 Mops/s` (n=2).
- **Threads=4:** Highest measured mean throughput was `mcs_exclusive` on `workload_a/zipfian` at `4.9743 Mops/s` (n=3).

### 2. Read-Heavy Workload Behavior (`workload_b`)
- `adaptive_extension` (t=1, zipfian, n=3): mean `1.6014 Mops/s`, +52.33% vs `pessimistic_rw`, P99 `1.80 us`.
- `mcs_exclusive` (t=1, zipfian, n=3): mean `1.8101 Mops/s`, +72.18% vs `pessimistic_rw`, P99 `1.47 us`.
- `opal_hybrid` (t=1, zipfian, n=3): mean `2.0214 Mops/s`, +92.28% vs `pessimistic_rw`, P99 `1.33 us`.
- `optimistic_version` (t=1, zipfian, n=3): mean `1.5990 Mops/s`, +52.10% vs `pessimistic_rw`, P99 `1.57 us`.
- `pessimistic_rw` (t=1, zipfian, n=3): mean `1.0513 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `2.23 us`.
- `adaptive_extension` (t=2, zipfian, n=3): mean `1.8874 Mops/s`, +4.47% vs `pessimistic_rw`, P99 `1.70 us`.
- `mcs_exclusive` (t=2, zipfian, n=3): mean `3.0794 Mops/s`, +70.44% vs `pessimistic_rw`, P99 `1.57 us`.
- `opal_hybrid` (t=2, zipfian, n=3): mean `1.7388 Mops/s`, -3.76% vs `pessimistic_rw`, P99 `1.93 us`.
- `optimistic_version` (t=2, zipfian, n=3): mean `3.4815 Mops/s`, +92.70% vs `pessimistic_rw`, P99 `1.43 us`.
- `pessimistic_rw` (t=2, zipfian, n=3): mean `1.8067 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `3.07 us`.
- `adaptive_extension` (t=4, zipfian, n=3): mean `2.3130 Mops/s`, +36.56% vs `pessimistic_rw`, P99 `1.67 us`.
- `mcs_exclusive` (t=4, zipfian, n=3): mean `0.2502 Mops/s`, -85.23% vs `pessimistic_rw`, P99 `193.30 us`.
- `opal_hybrid` (t=4, zipfian, n=3): mean `2.7515 Mops/s`, +62.46% vs `pessimistic_rw`, P99 `1.53 us`.
- `optimistic_version` (t=4, zipfian, n=3): mean `3.3859 Mops/s`, +99.92% vs `pessimistic_rw`, P99 `1.43 us`.
- `pessimistic_rw` (t=4, zipfian, n=3): mean `1.6937 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `4.80 us`.

### 3. Update-Heavy Workload Behavior (`workload_a`)
- `pessimistic_rw` (t=1, uniform, n=4): mean `1.5072 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `1.48 us`.
- `adaptive_extension` (t=1, zipfian, n=3): mean `1.9156 Mops/s`, +22.57% vs `pessimistic_rw`, P99 `1.17 us`.
- `mcs_exclusive` (t=1, zipfian, n=3): mean `2.2376 Mops/s`, +43.17% vs `pessimistic_rw`, P99 `1.00 us`.
- `opal_hybrid` (t=1, zipfian, n=3): mean `1.8959 Mops/s`, +21.31% vs `pessimistic_rw`, P99 `1.20 us`.
- `optimistic_version` (t=1, zipfian, n=3): mean `2.0610 Mops/s`, +31.87% vs `pessimistic_rw`, P99 `1.10 us`.
- `pessimistic_rw` (t=1, zipfian, n=3): mean `1.5629 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `1.40 us`.
- `adaptive_extension` (t=2, zipfian, n=3): mean `2.9871 Mops/s`, +35.51% vs `pessimistic_rw`, P99 `1.57 us`.
- `mcs_exclusive` (t=2, zipfian, n=3): mean `3.3824 Mops/s`, +53.44% vs `pessimistic_rw`, P99 `1.33 us`.
- `opal_hybrid` (t=2, zipfian, n=3): mean `2.3678 Mops/s`, +7.41% vs `pessimistic_rw`, P99 `2.30 us`.
- `optimistic_version` (t=2, zipfian, n=3): mean `3.1000 Mops/s`, +40.63% vs `pessimistic_rw`, P99 `2.20 us`.
- `pessimistic_rw` (t=2, zipfian, n=3): mean `2.2044 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `3.40 us`.
- `adaptive_extension` (t=4, zipfian, n=3): mean `3.6783 Mops/s`, +62.47% vs `pessimistic_rw`, P99 `2.90 us`.
- `mcs_exclusive` (t=4, zipfian, n=3): mean `4.9743 Mops/s`, +119.71% vs `pessimistic_rw`, P99 `1.33 us`.
- `opal_hybrid` (t=4, zipfian, n=3): mean `3.5838 Mops/s`, +58.29% vs `pessimistic_rw`, P99 `1.83 us`.
- `optimistic_version` (t=4, zipfian, n=3): mean `3.4832 Mops/s`, +53.85% vs `pessimistic_rw`, P99 `3.13 us`.
- `pessimistic_rw` (t=4, zipfian, n=3): mean `2.2640 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `18.93 us`.
- `adaptive_extension` (t=1, zipfian, n=2): mean `2.3969 Mops/s`, +1.68% vs `pessimistic_rw`, P99 `1.10 us`.
- `mcs_exclusive` (t=1, zipfian, n=2): mean `2.8604 Mops/s`, +21.34% vs `pessimistic_rw`, P99 `0.65 us`.
- `opal_hybrid` (t=1, zipfian, n=2): mean `2.2101 Mops/s`, -6.25% vs `pessimistic_rw`, P99 `1.15 us`.
- `optimistic_version` (t=1, zipfian, n=2): mean `2.9613 Mops/s`, +25.62% vs `pessimistic_rw`, P99 `0.80 us`.
- `pessimistic_rw` (t=1, zipfian, n=2): mean `2.3574 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `0.90 us`.
- `adaptive_extension` (t=2, zipfian, n=2): mean `3.4832 Mops/s`, +41.68% vs `pessimistic_rw`, P99 `1.55 us`.
- `mcs_exclusive` (t=2, zipfian, n=2): mean `4.7253 Mops/s`, +92.20% vs `pessimistic_rw`, P99 `0.85 us`.
- `opal_hybrid` (t=2, zipfian, n=2): mean `3.3693 Mops/s`, +37.05% vs `pessimistic_rw`, P99 `1.50 us`.
- `optimistic_version` (t=2, zipfian, n=2): mean `3.6516 Mops/s`, +48.53% vs `pessimistic_rw`, P99 `2.10 us`.
- `pessimistic_rw` (t=2, zipfian, n=2): mean `2.4585 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `2.95 us`.

### 4. Scan-Heavy Workload Behavior (`workload_e`)
- `adaptive_extension` (t=1, zipfian, n=3): mean `0.7988 Mops/s`, +18.87% vs `pessimistic_rw`, P99 `3.43 us`.
- `mcs_exclusive` (t=1, zipfian, n=3): mean `0.7955 Mops/s`, +18.39% vs `pessimistic_rw`, P99 `2.60 us`.
- `opal_hybrid` (t=1, zipfian, n=3): mean `0.9503 Mops/s`, +41.42% vs `pessimistic_rw`, P99 `2.43 us`.
- `optimistic_version` (t=1, zipfian, n=3): mean `1.1091 Mops/s`, +65.05% vs `pessimistic_rw`, P99 `2.00 us`.
- `pessimistic_rw` (t=1, zipfian, n=3): mean `0.6719 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `2.83 us`.
- `adaptive_extension` (t=2, zipfian, n=3): mean `1.4995 Mops/s`, +33.11% vs `pessimistic_rw`, P99 `2.43 us`.
- `mcs_exclusive` (t=2, zipfian, n=3): mean `0.6005 Mops/s`, -46.69% vs `pessimistic_rw`, P99 `4.37 us`.
- `opal_hybrid` (t=2, zipfian, n=3): mean `1.5584 Mops/s`, +38.33% vs `pessimistic_rw`, P99 `2.23 us`.
- `optimistic_version` (t=2, zipfian, n=3): mean `1.3024 Mops/s`, +15.60% vs `pessimistic_rw`, P99 `2.93 us`.
- `pessimistic_rw` (t=2, zipfian, n=3): mean `1.1266 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `3.80 us`.
- `adaptive_extension` (t=4, zipfian, n=3): mean `1.6076 Mops/s`, +15.64% vs `pessimistic_rw`, P99 `2.53 us`.
- `mcs_exclusive` (t=4, zipfian, n=3): mean `0.0582 Mops/s`, -95.81% vs `pessimistic_rw`, P99 `1370.73 us`.
- `opal_hybrid` (t=4, zipfian, n=3): mean `2.2940 Mops/s`, +65.02% vs `pessimistic_rw`, P99 `2.43 us`.
- `optimistic_version` (t=4, zipfian, n=3): mean `1.7558 Mops/s`, +26.30% vs `pessimistic_rw`, P99 `2.20 us`.
- `pessimistic_rw` (t=4, zipfian, n=3): mean `1.3901 Mops/s`, +0.00% vs `pessimistic_rw`, P99 `5.87 us`.

### 5. Tail Latency (`P50`, `P95`, `P99`)
- `phase_shift` | `adaptive_extension` | t=2: P50=`0.70 us`, P95=`1.53 us`, P99=`2.17 us`.
- `phase_shift` | `adaptive_extension` | t=4: P50=`0.67 us`, P95=`1.50 us`, P99=`4.77 us`.
- `workload_a` | `pessimistic_rw` | t=1: P50=`0.60 us`, P95=`1.07 us`, P99=`1.48 us`.
- `workload_a` | `adaptive_extension` | t=1: P50=`0.53 us`, P95=`0.90 us`, P99=`1.17 us`.
- `workload_a` | `mcs_exclusive` | t=1: P50=`0.50 us`, P95=`0.77 us`, P99=`1.00 us`.
- `workload_a` | `opal_hybrid` | t=1: P50=`0.53 us`, P95=`0.97 us`, P99=`1.20 us`.
- `workload_a` | `optimistic_version` | t=1: P50=`0.50 us`, P95=`0.87 us`, P99=`1.10 us`.
- `workload_a` | `pessimistic_rw` | t=1: P50=`0.63 us`, P95=`1.03 us`, P99=`1.40 us`.
- `workload_a` | `adaptive_extension` | t=2: P50=`0.70 us`, P95=`1.20 us`, P99=`1.57 us`.
- `workload_a` | `mcs_exclusive` | t=2: P50=`0.53 us`, P95=`1.07 us`, P99=`1.33 us`.
- `workload_a` | `opal_hybrid` | t=2: P50=`0.77 us`, P95=`1.77 us`, P99=`2.30 us`.
- `workload_a` | `optimistic_version` | t=2: P50=`0.60 us`, P95=`1.13 us`, P99=`2.20 us`.
- `workload_a` | `pessimistic_rw` | t=2: P50=`0.80 us`, P95=`1.63 us`, P99=`3.40 us`.
- `workload_a` | `adaptive_extension` | t=4: P50=`0.90 us`, P95=`1.60 us`, P99=`2.90 us`.
- `workload_a` | `mcs_exclusive` | t=4: P50=`0.60 us`, P95=`1.00 us`, P99=`1.33 us`.
- `workload_a` | `opal_hybrid` | t=4: P50=`0.90 us`, P95=`1.50 us`, P99=`1.83 us`.
- `workload_a` | `optimistic_version` | t=4: P50=`0.80 us`, P95=`1.87 us`, P99=`3.13 us`.
- `workload_a` | `pessimistic_rw` | t=4: P50=`1.10 us`, P95=`3.13 us`, P99=`18.93 us`.
- `workload_b` | `adaptive_extension` | t=1: P50=`0.60 us`, P95=`1.30 us`, P99=`1.80 us`.
- `workload_b` | `mcs_exclusive` | t=1: P50=`0.53 us`, P95=`1.00 us`, P99=`1.47 us`.
- `workload_b` | `opal_hybrid` | t=1: P50=`0.47 us`, P95=`0.97 us`, P99=`1.33 us`.
- `workload_b` | `optimistic_version` | t=1: P50=`0.53 us`, P95=`1.13 us`, P99=`1.57 us`.
- `workload_b` | `pessimistic_rw` | t=1: P50=`0.77 us`, P95=`1.53 us`, P99=`2.23 us`.
- `workload_b` | `adaptive_extension` | t=2: P50=`0.70 us`, P95=`1.20 us`, P99=`1.70 us`.
- `workload_b` | `mcs_exclusive` | t=2: P50=`0.57 us`, P95=`1.03 us`, P99=`1.57 us`.
- `workload_b` | `opal_hybrid` | t=2: P50=`0.63 us`, P95=`1.20 us`, P99=`1.93 us`.
- `workload_b` | `optimistic_version` | t=2: P50=`0.53 us`, P95=`1.03 us`, P99=`1.43 us`.
- `workload_b` | `pessimistic_rw` | t=2: P50=`0.90 us`, P95=`1.63 us`, P99=`3.07 us`.
- `workload_b` | `adaptive_extension` | t=4: P50=`0.60 us`, P95=`1.13 us`, P99=`1.67 us`.
- `workload_b` | `mcs_exclusive` | t=4: P50=`0.80 us`, P95=`50.20 us`, P99=`193.30 us`.
- `workload_b` | `opal_hybrid` | t=4: P50=`0.60 us`, P95=`1.13 us`, P99=`1.53 us`.
- `workload_b` | `optimistic_version` | t=4: P50=`0.60 us`, P95=`1.03 us`, P99=`1.43 us`.
- `workload_b` | `pessimistic_rw` | t=4: P50=`1.10 us`, P95=`1.83 us`, P99=`4.80 us`.
- `workload_e` | `adaptive_extension` | t=1: P50=`1.00 us`, P95=`2.17 us`, P99=`3.43 us`.
- `workload_e` | `mcs_exclusive` | t=1: P50=`1.13 us`, P95=`1.93 us`, P99=`2.60 us`.
- `workload_e` | `opal_hybrid` | t=1: P50=`0.83 us`, P95=`1.63 us`, P99=`2.43 us`.
- `workload_e` | `optimistic_version` | t=1: P50=`0.80 us`, P95=`1.57 us`, P99=`2.00 us`.
- `workload_e` | `pessimistic_rw` | t=1: P50=`1.37 us`, P95=`2.07 us`, P99=`2.83 us`.
- `workload_e` | `adaptive_extension` | t=2: P50=`1.10 us`, P95=`1.77 us`, P99=`2.43 us`.
- `workload_e` | `mcs_exclusive` | t=2: P50=`1.47 us`, P95=`2.20 us`, P99=`4.37 us`.
- `workload_e` | `opal_hybrid` | t=2: P50=`1.10 us`, P95=`1.70 us`, P99=`2.23 us`.
- `workload_e` | `optimistic_version` | t=2: P50=`1.00 us`, P95=`1.70 us`, P99=`2.93 us`.
- `workload_e` | `pessimistic_rw` | t=2: P50=`1.37 us`, P95=`2.20 us`, P99=`3.80 us`.
- `workload_e` | `adaptive_extension` | t=4: P50=`1.07 us`, P95=`1.70 us`, P99=`2.53 us`.
- `workload_e` | `mcs_exclusive` | t=4: P50=`1.40 us`, P95=`2.90 us`, P99=`1370.73 us`.
- `workload_e` | `opal_hybrid` | t=4: P50=`1.07 us`, P95=`1.67 us`, P99=`2.43 us`.
- `workload_e` | `optimistic_version` | t=4: P50=`1.00 us`, P95=`1.63 us`, P99=`2.20 us`.
- `workload_e` | `pessimistic_rw` | t=4: P50=`1.53 us`, P95=`2.40 us`, P99=`5.87 us`.
- `phase_shift` | `adaptive_extension` | t=2: P50=`0.25 us`, P95=`0.90 us`, P99=`1.30 us`.
- `workload_a` | `adaptive_extension` | t=1: P50=`0.45 us`, P95=`0.90 us`, P99=`1.10 us`.
- `workload_a` | `mcs_exclusive` | t=1: P50=`0.30 us`, P95=`0.50 us`, P99=`0.65 us`.
- `workload_a` | `opal_hybrid` | t=1: P50=`0.45 us`, P95=`0.95 us`, P99=`1.15 us`.
- `workload_a` | `optimistic_version` | t=1: P50=`0.30 us`, P95=`0.60 us`, P99=`0.80 us`.
- `workload_a` | `pessimistic_rw` | t=1: P50=`0.40 us`, P95=`0.65 us`, P99=`0.90 us`.
- `workload_a` | `adaptive_extension` | t=2: P50=`0.55 us`, P95=`1.20 us`, P99=`1.55 us`.
- `workload_a` | `mcs_exclusive` | t=2: P50=`0.40 us`, P95=`0.70 us`, P99=`0.85 us`.
- `workload_a` | `opal_hybrid` | t=2: P50=`0.55 us`, P95=`1.20 us`, P99=`1.50 us`.
- `workload_a` | `optimistic_version` | t=2: P50=`0.50 us`, P95=`1.10 us`, P99=`2.10 us`.
- `workload_a` | `pessimistic_rw` | t=2: P50=`0.70 us`, P95=`1.35 us`, P99=`2.95 us`.

### 6. MCS Locking Behavior (`mcs_exclusive`)
- `workload_a` (t=1): `2.2376 Mops/s`, P99=`1.00 us` (exclusive per-partition queue synchronization).
- `workload_a` (t=2): `3.3824 Mops/s`, P99=`1.33 us` (exclusive per-partition queue synchronization).
- `workload_a` (t=4): `4.9743 Mops/s`, P99=`1.33 us` (exclusive per-partition queue synchronization).
- `workload_b` (t=1): `1.8101 Mops/s`, P99=`1.47 us` (exclusive per-partition queue synchronization).
- `workload_b` (t=2): `3.0794 Mops/s`, P99=`1.57 us` (exclusive per-partition queue synchronization).
- `workload_b` (t=4): `0.2502 Mops/s`, P99=`193.30 us` (exclusive per-partition queue synchronization).
- `workload_e` (t=1): `0.7955 Mops/s`, P99=`2.60 us` (exclusive per-partition queue synchronization).
- `workload_e` (t=2): `0.6005 Mops/s`, P99=`4.37 us` (exclusive per-partition queue synchronization).
- `workload_e` (t=4): `0.0582 Mops/s`, P99=`1370.73 us` (exclusive per-partition queue synchronization).
- `workload_a` (t=1): `2.8604 Mops/s`, P99=`0.65 us` (exclusive per-partition queue synchronization).
- `workload_a` (t=2): `4.7253 Mops/s`, P99=`0.85 us` (exclusive per-partition queue synchronization).

### 7. Optimistic Read Success and Abort Behavior
- `phase_shift` | `adaptive_extension` | t=2: mean optimistic abort rate = `2.79%`.
- `phase_shift` | `adaptive_extension` | t=4: mean optimistic abort rate = `5.65%`.
- `workload_a` | `adaptive_extension` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_a` | `opal_hybrid` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_a` | `optimistic_version` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_a` | `adaptive_extension` | t=2: mean optimistic abort rate = `5.98%`.
- `workload_a` | `opal_hybrid` | t=2: mean optimistic abort rate = `7.53%`.
- `workload_a` | `optimistic_version` | t=2: mean optimistic abort rate = `9.83%`.
- `workload_a` | `adaptive_extension` | t=4: mean optimistic abort rate = `14.93%`.
- `workload_a` | `opal_hybrid` | t=4: mean optimistic abort rate = `18.45%`.
- `workload_a` | `optimistic_version` | t=4: mean optimistic abort rate = `21.21%`.
- `workload_b` | `adaptive_extension` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_b` | `opal_hybrid` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_b` | `optimistic_version` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_b` | `adaptive_extension` | t=2: mean optimistic abort rate = `1.13%`.
- `workload_b` | `opal_hybrid` | t=2: mean optimistic abort rate = `1.25%`.
- `workload_b` | `optimistic_version` | t=2: mean optimistic abort rate = `1.57%`.
- `workload_b` | `adaptive_extension` | t=4: mean optimistic abort rate = `2.01%`.
- `workload_b` | `opal_hybrid` | t=4: mean optimistic abort rate = `2.23%`.
- `workload_b` | `optimistic_version` | t=4: mean optimistic abort rate = `2.80%`.
- `workload_e` | `adaptive_extension` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_e` | `opal_hybrid` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_e` | `optimistic_version` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_e` | `adaptive_extension` | t=2: mean optimistic abort rate = `0.49%`.
- `workload_e` | `opal_hybrid` | t=2: mean optimistic abort rate = `0.64%`.
- `workload_e` | `optimistic_version` | t=2: mean optimistic abort rate = `0.82%`.
- `workload_e` | `adaptive_extension` | t=4: mean optimistic abort rate = `1.16%`.
- `workload_e` | `opal_hybrid` | t=4: mean optimistic abort rate = `1.84%`.
- `workload_e` | `optimistic_version` | t=4: mean optimistic abort rate = `1.66%`.
- `phase_shift` | `adaptive_extension` | t=2: mean optimistic abort rate = `0.70%`.
- `workload_a` | `adaptive_extension` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_a` | `opal_hybrid` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_a` | `optimistic_version` | t=1: mean optimistic abort rate = `0.00%`.
- `workload_a` | `adaptive_extension` | t=2: mean optimistic abort rate = `1.25%`.
- `workload_a` | `opal_hybrid` | t=2: mean optimistic abort rate = `1.40%`.
- `workload_a` | `optimistic_version` | t=2: mean optimistic abort rate = `2.42%`.

### 8. Update Batching Effectiveness
- `phase_shift` | `adaptive_extension` | t=2: mean batch size = `1.47` updates/batch.
- `phase_shift` | `adaptive_extension` | t=4: mean batch size = `1.98` updates/batch.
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
- `phase_shift` | `adaptive_extension` | t=2: mean batch size = `1.42` updates/batch.
- `workload_a` | `adaptive_extension` | t=1: mean batch size = `1.00` updates/batch.
- `workload_a` | `opal_hybrid` | t=1: mean batch size = `1.00` updates/batch.
- `workload_a` | `adaptive_extension` | t=2: mean batch size = `1.02` updates/batch.
- `workload_a` | `opal_hybrid` | t=2: mean batch size = `1.02` updates/batch.

### 9. Structural Modification Overhead
- `workload_e` | `adaptive_extension` | t=1: `19373` total splits across 3 run(s).
- `workload_e` | `mcs_exclusive` | t=1: `19301` total splits across 3 run(s).
- `workload_e` | `opal_hybrid` | t=1: `23072` total splits across 3 run(s).
- `workload_e` | `optimistic_version` | t=1: `26924` total splits across 3 run(s).
- `workload_e` | `pessimistic_rw` | t=1: `16289` total splits across 3 run(s).
- `workload_e` | `adaptive_extension` | t=2: `36222` total splits across 3 run(s).
- `workload_e` | `mcs_exclusive` | t=2: `14468` total splits across 3 run(s).
- `workload_e` | `opal_hybrid` | t=2: `37645` total splits across 3 run(s).
- `workload_e` | `optimistic_version` | t=2: `31472` total splits across 3 run(s).
- `workload_e` | `pessimistic_rw` | t=2: `27110` total splits across 3 run(s).
- `workload_e` | `adaptive_extension` | t=4: `38224` total splits across 3 run(s).
- `workload_e` | `mcs_exclusive` | t=4: `1415` total splits across 3 run(s).
- `workload_e` | `opal_hybrid` | t=4: `53587` total splits across 3 run(s).
- `workload_e` | `optimistic_version` | t=4: `42096` total splits across 3 run(s).
- `workload_e` | `pessimistic_rw` | t=4: `33358` total splits across 3 run(s).

### 10. Adaptive Phase-Controller Behavior (`adaptive_extension`)
- `phase_shift` (t=2): mean state transitions = `45.33`.
- `phase_shift` (t=4): mean state transitions = `58.33`.
- `workload_a` (t=1): mean state transitions = `1.00`.
- `workload_a` (t=2): mean state transitions = `88.67`.
- `workload_a` (t=4): mean state transitions = `96.33`.
- `workload_b` (t=1): mean state transitions = `0.00`.
- `workload_b` (t=2): mean state transitions = `68.00`.
- `workload_b` (t=4): mean state transitions = `72.00`.
- `workload_e` (t=1): mean state transitions = `97.00`.
- `workload_e` (t=2): mean state transitions = `94.67`.
- `workload_e` (t=4): mean state transitions = `94.00`.
- `phase_shift` (t=2): mean state transitions = `44.00`.
- `workload_a` (t=1): mean state transitions = `1.00`.
- `workload_a` (t=2): mean state transitions = `30.50`.

### Methodological Caveat

- Statistical comparisons treat each independent repetition (`n_valid`) as one experimental unit. Where `n_valid < 5` or `is_smoke_test == 1`, findings are exploratory and cannot support generalizable significance claims.
