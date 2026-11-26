#!/usr/bin/env bash
set -euo pipefail

# OpalLock-Bench One-Command Reproducibility Entrypoint (Phase 4)
#
# In Phase 4, this script executes:
#   1. Configure and build the C++20 CMake project (with optional sanitizers).
#   2. Run CTest (foundation, B+ Tree, baselines, concurrent stress, hybrid sync,
#      benchmark harness tests, CLI validation, sequential equivalence check).
#   3. Run a short labeled SMOKE benchmark if OPALLOCK_RUN_SMOKE=1 (or full suite if
#      OPALLOCK_RUN_FULL=1) into results/.
#   4. Validate CSV check state via analysis/plot_results.py --check.
#
# Publication figure rendering and statistical report generation belong to Phase 5.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OPALLOCK_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${OPALLOCK_BUILD_DIR:-${OPALLOCK_ROOT}/build}"
BUILD_TYPE="${OPALLOCK_BUILD_TYPE:-Release}"
ENABLE_ASAN="${OPALLOCK_ENABLE_ASAN:-OFF}"
ENABLE_TSAN="${OPALLOCK_ENABLE_TSAN:-OFF}"

if ! command -v cmake >/dev/null 2>&1; then
    echo "Error: cmake (>= 3.20) is required but was not found on PATH." >&2
    exit 1
fi

if ! command -v ctest >/dev/null 2>&1; then
    echo "Error: ctest is required but was not found on PATH." >&2
    exit 1
fi

echo "==> Configuring OpalLock-Bench (${BUILD_TYPE}, ASan/UBSan=${ENABLE_ASAN}, TSan=${ENABLE_TSAN})..."
cmake -S "${OPALLOCK_ROOT}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
    -DOPALLOCK_ENABLE_ASAN="${ENABLE_ASAN}" \
    -DOPALLOCK_ENABLE_TSAN="${ENABLE_TSAN}"

echo "==> Building OpalLock-Bench..."
cmake --build "${BUILD_DIR}" --config "${BUILD_TYPE}" --parallel

echo "==> Running CTest suite..."
ctest --test-dir "${BUILD_DIR}" --build-config "${BUILD_TYPE}" --output-on-failure

BENCH_BIN=""
if [[ -x "${BUILD_DIR}/opallock_bench" ]]; then
    BENCH_BIN="${BUILD_DIR}/opallock_bench"
elif [[ -x "${BUILD_DIR}/${BUILD_TYPE}/opallock_bench.exe" ]]; then
    BENCH_BIN="${BUILD_DIR}/${BUILD_TYPE}/opallock_bench.exe"
elif [[ -x "${BUILD_DIR}/opallock_bench.exe" ]]; then
    BENCH_BIN="${BUILD_DIR}/opallock_bench.exe"
fi

if [[ -n "${BENCH_BIN}" ]]; then
    echo "==> Validating config and sequential reference equivalence..."
    "${BENCH_BIN}" --config "${OPALLOCK_ROOT}/config/experiments.yaml" --validate-only
    "${BENCH_BIN}" --validate-correctness --seed 42

    if [[ "${OPALLOCK_RUN_SMOKE:-0}" == "1" ]]; then
        echo "==> Running labeled SMOKE benchmark..."
        "${BENCH_BIN}" --smoke --workload all --threads 1,2 --distribution zipfian --seed 42 \
            --output-dir "${OPALLOCK_ROOT}/results"
    elif [[ "${OPALLOCK_RUN_FULL:-0}" == "1" ]]; then
        echo "==> Running full benchmark suite from config/experiments.yaml..."
        "${BENCH_BIN}" --config "${OPALLOCK_ROOT}/config/experiments.yaml" --run-suite \
            --output-dir "${OPALLOCK_ROOT}/results"
    fi
fi

if command -v python3 >/dev/null 2>&1; then
    python3 "${OPALLOCK_ROOT}/analysis/plot_results.py" --check
elif command -v python >/dev/null 2>&1; then
    python "${OPALLOCK_ROOT}/analysis/plot_results.py" --check
fi

# TODO(Phase 5): Generate statistical summary and publication figures -> figures/*.png

echo "==> Phase 4 build and verification complete."
