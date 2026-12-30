#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: scripts/profile_perf.sh [options]

Runs the M5.3 hardware profiling and benchmarking suite on the 'profile' preset
(-O2 -g -fno-omit-frame-pointer, NO sanitizers):
  1. Builds 'bench_performance' and 'test_qa_soak' on the 'profile' preset.
  2. Runs native C++20/Qt6 microbenchmarks (10,000+ node vault, FTS5, ImagePipeline,
     cold startup, SQLite pager cacheUsedBytes before/after releaseMemory).
  3. Runs 'test_qa_soak' under both STE_SOAK_UNBOUNDED_ARENAS=1 (current prod glibc)
     and default 2-arena mode.
  4. Captures Main Thread CPU hotspots with 'perf record -F 999 -g --call-graph fp'
     (falling back to '--call-graph dwarf' if frame-pointer stacks are truncated)
     and prints 'perf report --stdio --no-children --percent-limit 1'.
  5. Captures disk I/O syscalls with 'strace -f -y -C -e trace=write,pwrite64,fsync,fdatasync'
     to verify 0 DB writes/fsyncs during an idle window (default 120s, NFR-05) and
     count writes/fsyncs during a single edited auto-save cycle.

Options:
  --idle-seconds <N>   Idle window duration for strace NFR-05 check (default: 120)
  --quick              Use quick mode for microbenchmarks and perf workload
  --dwarf              Force perf '--call-graph dwarf' instead of 'fp'
  --skip-bench         Skip microbenchmarks
  --skip-soak          Skip test_qa_soak runs
  --skip-perf          Skip perf CPU hotspot capture
  --skip-strace        Skip strace idle & auto-save capture
  -h, --help           Show this help
EOF
}

IDLE_SECONDS=120
QUICK=0
FORCE_DWARF=0
SKIP_BENCH=0
SKIP_SOAK=0
SKIP_PERF=0
SKIP_STRACE=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        --idle-seconds)
            IDLE_SECONDS="${2:?Missing value for --idle-seconds}"
            shift 2
            ;;
        --quick)
            QUICK=1
            shift
            ;;
        --dwarf)
            FORCE_DWARF=1
            shift
            ;;
        --skip-bench)
            SKIP_BENCH=1
            shift
            ;;
        --skip-soak)
            SKIP_SOAK=1
            shift
            ;;
        --skip-perf)
            SKIP_PERF=1
            shift
            ;;
        --skip-strace)
            SKIP_STRACE=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "ERROR: Unknown option '$1'." >&2
            usage
            exit 1
            ;;
    esac
done

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
WORK_DIR="$(mktemp -d /tmp/ste_perf_XXXXXX)"
trap 'rm -rf "${WORK_DIR}"' EXIT

require_cmd() {
    local cmd="$1"
    if ! command -v "${cmd}" >/dev/null 2>&1; then
        echo "ERROR: Required tool '${cmd}' was not found in PATH." >&2
        exit 1
    fi
}

require_cmd cmake
if [[ "${SKIP_PERF}" -eq 0 ]]; then
    require_cmd perf
fi
if [[ "${SKIP_STRACE}" -eq 0 ]]; then
    require_cmd strace
fi

echo "========================================================================"
echo "[1/5] Building profile targets (RelWithDebInfo, -O2 -g -fno-omit-frame-pointer)"
echo "========================================================================"
if [[ ! -f "${REPO_ROOT}/build/profile/build.ninja" ]]; then
    cmake --preset profile -S "${REPO_ROOT}"
fi
cmake --build --preset profile --target bench_performance test_qa_soak

BENCH_BIN="${REPO_ROOT}/build/profile/tests/bench_performance"
SOAK_BIN="${REPO_ROOT}/build/profile/tests/test_qa_soak"

if [[ "${SKIP_BENCH}" -eq 0 ]]; then
    echo
    echo "========================================================================"
    echo "[2/5] Running native C++20/Qt6 microbenchmarks (profile preset)"
    echo "========================================================================"
    BENCH_VAULT="${WORK_DIR}/bench_10k.db"
    if [[ "${QUICK}" -eq 1 ]]; then
        QT_QPA_PLATFORM=offscreen STE_BENCH_QUICK=1 "${BENCH_BIN}" --vault "${BENCH_VAULT}"
    else
        QT_QPA_PLATFORM=offscreen "${BENCH_BIN}" --vault "${BENCH_VAULT}"
    fi
fi

if [[ "${SKIP_SOAK}" -eq 0 ]]; then
    echo
    echo "========================================================================"
    echo "[3/5] Running test_qa_soak on profile preset (unbounded vs 2-arena)"
    echo "========================================================================"
    echo "--- Mode A: STE_SOAK_UNBOUNDED_ARENAS=1 (current unoptimized prod glibc) ---"
    QT_QPA_PLATFORM=offscreen STE_SOAK_UNBOUNDED_ARENAS=1 "${SOAK_BIN}" || true
    echo
    echo "--- Mode B: Default 2-arena mode (M_ARENA_MAX=2, M_MMAP_THRESHOLD=256k) ---"
    QT_QPA_PLATFORM=offscreen "${SOAK_BIN}"
fi

if [[ "${SKIP_PERF}" -eq 0 ]]; then
    echo
    echo "========================================================================"
    echo "[4/5] Capturing Main Thread CPU hotspots with perf (profile preset)"
    echo "========================================================================"
    PERF_VAULT="${WORK_DIR}/perf_10k.db"
    if [[ -f "${WORK_DIR}/bench_10k.db" ]]; then
        cp "${WORK_DIR}/bench_10k.db" "${PERF_VAULT}"
    else
        if [[ "${QUICK}" -eq 1 ]]; then
            QT_QPA_PLATFORM=offscreen "${BENCH_BIN}" --mode prepare-vault --quick --vault "${PERF_VAULT}"
        else
            QT_QPA_PLATFORM=offscreen "${BENCH_BIN}" --mode prepare-vault --vault "${PERF_VAULT}"
        fi
    fi

    PERF_DATA="${WORK_DIR}/perf.data"
    PERF_REPORT="${WORK_DIR}/perf_report.txt"
    PERF_FLAT="${WORK_DIR}/perf_flat.txt"
    CALLGRAPH_MODE="fp"
    if [[ "${FORCE_DWARF}" -eq 1 ]]; then
        CALLGRAPH_MODE="dwarf"
    fi

    PERF_ARGS=(--mode perf-workload --vault "${PERF_VAULT}")
    if [[ "${QUICK}" -eq 1 ]]; then
        PERF_ARGS+=(--quick)
    fi

    LC_ALL=C QT_QPA_PLATFORM=offscreen perf record -F 999 -g --call-graph "${CALLGRAPH_MODE}" \
        -o "${PERF_DATA}" -- "${BENCH_BIN}" "${PERF_ARGS[@]}"

    LC_ALL=C perf report -i "${PERF_DATA}" --stdio --no-children --no-call-graph --percent-limit 1 > "${PERF_FLAT}"
    LC_ALL=C perf report -i "${PERF_DATA}" --stdio --no-children --percent-limit 1 --max-stack 10 > "${PERF_REPORT}"

    # Fallback to DWARF if fp stacks failed to unwind any ste:: frames.
    if [[ "${CALLGRAPH_MODE}" == "fp" ]] && ! grep -q "ste::" "${PERF_REPORT}"; then
        echo "[perf] Frame-pointer unwind did not capture ste:: frames; retrying with --call-graph dwarf..."
        CALLGRAPH_MODE="dwarf"
        LC_ALL=C QT_QPA_PLATFORM=offscreen perf record -F 999 -g --call-graph dwarf \
            -o "${PERF_DATA}" -- "${BENCH_BIN}" "${PERF_ARGS[@]}"
        LC_ALL=C perf report -i "${PERF_DATA}" --stdio --no-children --no-call-graph --percent-limit 1 > "${PERF_FLAT}"
        LC_ALL=C perf report -i "${PERF_DATA}" --stdio --no-children --percent-limit 1 --max-stack 10 > "${PERF_REPORT}"
    fi

    echo "--- perf flat hotspots (${CALLGRAPH_MODE}, --no-children --no-call-graph --percent-limit 1) ---"
    cat "${PERF_FLAT}"
    echo
    echo "--- perf call-graph excerpt (${CALLGRAPH_MODE}, --no-children --percent-limit 1) ---"
    head -n 140 "${PERF_REPORT}"
fi

if [[ "${SKIP_STRACE}" -eq 0 ]]; then
    echo
    echo "========================================================================"
    echo "[5/5] Capturing disk I/O syscalls with strace (idle=${IDLE_SECONDS}s + autosave)"
    echo "========================================================================"
    STRACE_IDLE_DB="${WORK_DIR}/strace_idle.db"
    STRACE_SAVE_DB="${WORK_DIR}/strace_autosave.db"
    QT_QPA_PLATFORM=offscreen "${BENCH_BIN}" --mode prepare-vault --quick --vault "${STRACE_IDLE_DB}"
    cp "${STRACE_IDLE_DB}" "${STRACE_SAVE_DB}"

    IDLE_LOG="${WORK_DIR}/strace_idle.log"
    SAVE_LOG="${WORK_DIR}/strace_autosave.log"

    echo "--- strace IDLE window (${IDLE_SECONDS}s, NFR-05 zero-write check) ---"
    LC_ALL=C QT_QPA_PLATFORM=offscreen strace -f -y -C -e trace=write,pwrite64,fsync,fdatasync \
        -o "${IDLE_LOG}" -- \
        "${BENCH_BIN}" --mode strace-idle --vault "${STRACE_IDLE_DB}" --idle-seconds "${IDLE_SECONDS}"

    echo "--- strace IDLE window DB/WAL syscalls strictly between BEGIN and END ---"
    IDLE_DB_SYSCALLS="$(awk '/STRACE_IDLE_BEGIN/{flag=1;next}/STRACE_IDLE_END/{flag=0}flag' "${IDLE_LOG}" \
        | grep -E "${STRACE_IDLE_DB}" || true)"
    IDLE_DB_COUNT=0
    if [[ -n "${IDLE_DB_SYSCALLS}" ]]; then
        IDLE_DB_COUNT="$(printf '%s\n' "${IDLE_DB_SYSCALLS}" | wc -l)"
        printf '%s\n' "${IDLE_DB_SYSCALLS}"
    fi
    echo "IDLE_WINDOW_DB_SYSCALL_COUNT=${IDLE_DB_COUNT}"
    echo "--- strace IDLE summary table (-C, full process lifetime) ---"
    awk '/^% time/{flag=1}flag' "${IDLE_LOG}"

    echo
    echo "--- strace SINGLE EDITED AUTO-SAVE cycle ---"
    LC_ALL=C QT_QPA_PLATFORM=offscreen strace -f -y -C -e trace=write,pwrite64,fsync,fdatasync \
        -o "${SAVE_LOG}" -- \
        "${BENCH_BIN}" --mode strace-autosave --vault "${STRACE_SAVE_DB}"

    echo "--- strace AUTO-SAVE DB/WAL syscalls strictly between BEGIN and END ---"
    SAVE_DB_SYSCALLS="$(awk '/STRACE_AUTOSAVE_BEGIN/{flag=1;next}/STRACE_AUTOSAVE_END/{flag=0}flag' "${SAVE_LOG}" \
        | grep -E "${STRACE_SAVE_DB}" || true)"
    if [[ -n "${SAVE_DB_SYSCALLS}" ]]; then
        printf '%s\n' "${SAVE_DB_SYSCALLS}"
        echo "--- Auto-save DB/WAL syscall breakdown ---"
        for sc in write pwrite64 fsync fdatasync; do
            cnt="$(printf '%s\n' "${SAVE_DB_SYSCALLS}" | grep -cE "\b${sc}\(" || true)"
            echo "  ${sc}: ${cnt}"
        done
    else
        echo "WARNING: No DB/WAL syscalls matched between BEGIN and END!" >&2
    fi
    echo "--- strace AUTO-SAVE summary table (-C, full process lifetime) ---"
    awk '/^% time/{flag=1}flag' "${SAVE_LOG}"

    if [[ "${IDLE_DB_COUNT}" -ne 0 ]]; then
        echo "ERROR: Expected 0 DB/WAL write/fsync syscalls during idle window, found ${IDLE_DB_COUNT}." >&2
        exit 1
    fi
fi

echo
echo "========================================================================"
echo "profile_perf.sh completed successfully."
echo "========================================================================"
