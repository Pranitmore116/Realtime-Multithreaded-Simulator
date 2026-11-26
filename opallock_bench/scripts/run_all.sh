#!/usr/bin/env bash
set -euo pipefail

# Compatibility wrapper delegating to opallock_bench/run_all.sh.
# Preserves Phase 4 environment flags (OPALLOCK_RUN_SMOKE / OPALLOCK_RUN_FULL).

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OPALLOCK_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

if [[ "${OPALLOCK_RUN_FULL:-0}" == "1" ]]; then
    export OPALLOCK_MODE="full"
elif [[ "${OPALLOCK_RUN_SMOKE:-0}" == "1" ]]; then
    export OPALLOCK_MODE="smoke"
elif [[ -z "${OPALLOCK_MODE:-}" ]]; then
    # Preserve Phase 4 behavior where default script runs build+tests+check unless full/smoke selected.
    export OPALLOCK_MODE="smoke"
fi

exec "${OPALLOCK_ROOT}/run_all.sh" "$@"
