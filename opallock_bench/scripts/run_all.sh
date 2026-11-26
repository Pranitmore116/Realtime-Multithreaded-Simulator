#!/usr/bin/env bash
set -euo pipefail

# OpalLock-Bench One-Command Reproducibility Entrypoint (Phase 2)
#
# In Phase 2, this script executes the genuinely implemented stages:
#   1. Configure and build the C++20 CMake project (with optional sanitizers).
#   2. Run CTest (foundation, B+ Tree, synchronization, concurrent stress, CLI).
#   3. Validate config/experiments.yaml via CLI.
#   4. Verify the analysis script in non-fabricating check mode.
#
# OPAL hybrid execution, YCSB benchmark sweeps, and plot generation remain
# reserved for Phases 3-5.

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

echo "==> Validating experiment configuration via CLI..."
if [[ -x "${BUILD_DIR}/opallock_bench" ]]; then
    "${BUILD_DIR}/opallock_bench" --config "${OPALLOCK_ROOT}/config/experiments.yaml" --validate-only
elif [[ -x "${BUILD_DIR}/${BUILD_TYPE}/opallock_bench.exe" ]]; then
    "${BUILD_DIR}/${BUILD_TYPE}/opallock_bench.exe" --config "${OPALLOCK_ROOT}/config/experiments.yaml" --validate-only
elif [[ -x "${BUILD_DIR}/opallock_bench.exe" ]]; then
    "${BUILD_DIR}/opallock_bench.exe" --config "${OPALLOCK_ROOT}/config/experiments.yaml" --validate-only
fi

if command -v python3 >/dev/null 2>&1; then
    python3 "${OPALLOCK_ROOT}/analysis/plot_results.py" --check
elif command -v python >/dev/null 2>&1; then
    python "${OPALLOCK_ROOT}/analysis/plot_results.py" --check
fi

# TODO(Phase 3): Implement OpalHybridLock (optimistic reads, fp update batching, MCS SMOs).
# TODO(Phase 4): Execute YCSB-A, YCSB-B, YCSB-E, and dynamic phase-shift sweep -> results/*.csv
# TODO(Phase 5): Generate throughput, tail-latency, and phase-shift figures -> figures/*.png

echo "==> Phase 2 build and verification complete."
