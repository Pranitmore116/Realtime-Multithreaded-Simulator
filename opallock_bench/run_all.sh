#!/usr/bin/env bash
set -euo pipefail

# OpalLock-Bench End-to-End Reproducibility Pipeline
#
# Usage:
#   ./run_all.sh                         # Default: OPALLOCK_MODE=smoke
#   OPALLOCK_MODE=full ./run_all.sh      # Full experiment suite (config/experiments.yaml)
#   OPALLOCK_ANALYSIS_ONLY=1 ./run_all.sh # Skip CMake/CTest; validate/analyze/plot existing results

OPALLOCK_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MODE="${OPALLOCK_MODE:-smoke}"
BUILD_DIR="${OPALLOCK_BUILD_DIR:-${OPALLOCK_ROOT}/build}"
BUILD_TYPE="${OPALLOCK_BUILD_TYPE:-Release}"
ENABLE_ASAN="${OPALLOCK_ENABLE_ASAN:-OFF}"
ENABLE_TSAN="${OPALLOCK_ENABLE_TSAN:-OFF}"
ANALYSIS_ONLY="${OPALLOCK_ANALYSIS_ONLY:-0}"

if [[ "${MODE}" != "smoke" && "${MODE}" != "full" ]]; then
    echo "Error: invalid OPALLOCK_MODE='${MODE}'. Expected 'smoke' or 'full'." >&2
    exit 1
fi

PYTHON_BIN="${OPALLOCK_PYTHON:-}"
if [[ -z "${PYTHON_BIN}" ]]; then
    if command -v python3 >/dev/null 2>&1; then
        PYTHON_BIN="python3"
    elif command -v python >/dev/null 2>&1; then
        PYTHON_BIN="python"
    else
        echo "Error: Python 3 (>= 3.10) is required but neither python3 nor python was found on PATH." >&2
        exit 1
    fi
fi

if [[ "${ANALYSIS_ONLY}" != "1" ]]; then
    if ! command -v cmake >/dev/null 2>&1; then
        echo "Error: cmake (>= 3.20) is required to build C++20 targets, but was not found on PATH." >&2
        echo "Tip: install CMake + GCC 11+/Clang 14+, or re-run with OPALLOCK_ANALYSIS_ONLY=1 to run Python checks only." >&2
        exit 1
    fi
    if ! command -v ctest >/dev/null 2>&1; then
        echo "Error: ctest is required to execute C++ test suites, but was not found on PATH." >&2
        exit 1
    fi

    echo "==> [1/7] Configuring CMake (${BUILD_TYPE}, ASan/UBSan=${ENABLE_ASAN}, TSan=${ENABLE_TSAN})..."
    cmake -S "${OPALLOCK_ROOT}" -B "${BUILD_DIR}" \
        -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
        -DOPALLOCK_ENABLE_ASAN="${ENABLE_ASAN}" \
        -DOPALLOCK_ENABLE_TSAN="${ENABLE_TSAN}"

    echo "==> [2/7] Building C++20 benchmark and tests..."
    cmake --build "${BUILD_DIR}" --config "${BUILD_TYPE}" --parallel

    echo "==> [3/7] Running CTest suite..."
    ctest --test-dir "${BUILD_DIR}" --build-config "${BUILD_TYPE}" --output-on-failure

    BENCH_BIN=""
    if [[ -x "${BUILD_DIR}/opallock_bench" ]]; then
        BENCH_BIN="${BUILD_DIR}/opallock_bench"
    elif [[ -x "${BUILD_DIR}/${BUILD_TYPE}/opallock_bench.exe" ]]; then
        BENCH_BIN="${BUILD_DIR}/${BUILD_TYPE}/opallock_bench.exe"
    elif [[ -x "${BUILD_DIR}/opallock_bench.exe" ]]; then
        BENCH_BIN="${BUILD_DIR}/opallock_bench.exe"
    fi

    if [[ -z "${BENCH_BIN}" ]]; then
        echo "Error: built benchmark binary opallock_bench was not found in ${BUILD_DIR}." >&2
        exit 1
    fi

    echo "==> [4/7] Validating configuration and sequential std::map equivalence..."
    "${BENCH_BIN}" --config "${OPALLOCK_ROOT}/config/experiments.yaml" --validate-only
    "${BENCH_BIN}" --validate-correctness --seed 42

    if [[ "${MODE}" == "smoke" ]]; then
        echo "==> [5/7] Running labeled SMOKE experiments (non-destructive append via unique run_id)..."
        "${BENCH_BIN}" --smoke --workload A --threads 1,2 --distribution zipfian --seed 42 \
            --output-dir "${OPALLOCK_ROOT}/results"
        "${BENCH_BIN}" --smoke --workload phase-shift --threads 2 --duration 6 --adaptive true --seed 42 \
            --output-dir "${OPALLOCK_ROOT}/results"
    else
        echo "==> [5/7] Running FULL benchmark suite from config/experiments.yaml..."
        "${BENCH_BIN}" --config "${OPALLOCK_ROOT}/config/experiments.yaml" --run-suite \
            --output-dir "${OPALLOCK_ROOT}/results"
    fi
else
    echo "==> OPALLOCK_ANALYSIS_ONLY=1: skipping CMake build and C++ benchmark execution."
fi

echo "==> [6/7] Running Python analysis unit tests and validating CSV results..."
"${PYTHON_BIN}" -B -m unittest "${OPALLOCK_ROOT}/tests/test_analysis.py" -v
"${PYTHON_BIN}" -B "${OPALLOCK_ROOT}/analysis/validate_results.py" --results-dir "${OPALLOCK_ROOT}/results"
"${PYTHON_BIN}" -B "${OPALLOCK_ROOT}/analysis/analyze_results.py" --results-dir "${OPALLOCK_ROOT}/results"

echo "==> [7/7] Checking/generating research figures..."
"${PYTHON_BIN}" -B "${OPALLOCK_ROOT}/analysis/generate_plots.py" \
    --results-dir "${OPALLOCK_ROOT}/results" \
    --figures-dir "${OPALLOCK_ROOT}/results/figures" --check

if ! "${PYTHON_BIN}" -B "${OPALLOCK_ROOT}/analysis/generate_plots.py" \
    --results-dir "${OPALLOCK_ROOT}/results" \
    --figures-dir "${OPALLOCK_ROOT}/results/figures"; then
    echo "Error: figure generation failed. Install optional plotting dependencies via:" >&2
    echo "  ${PYTHON_BIN} -m pip install -r ${OPALLOCK_ROOT}/analysis/requirements.txt" >&2
    exit 1
fi

echo "==> OpalLock-Bench reproduction pipeline complete (mode=${MODE})."
