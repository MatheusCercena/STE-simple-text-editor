#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: scripts/profile_memory.sh [target_name] [target_args...]

Runs a two-phase memory verification and profiling pipeline:
  1. Builds and runs the target with the 'debug-asan' preset (ASan + LSan + UBSan).
     Aborts immediately on any sanitizer or test error.
  2. Builds the target with the 'profile' preset (RelWithDebInfo, -O2 -g, no sanitizers).
  3. Profiles the target with 'heaptrack -o /tmp/ste_profile' under QT_QPA_PLATFORM=offscreen.
  4. Prints a top-15 summary of peaks, leaks, and temporary allocations via 'heaptrack_print'.

Arguments:
  target_name   CMake test or executable target name (default: test_qa_soak)
  target_args   Optional extra arguments forwarded to the target binary
EOF
}

if [[ "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
    usage
    exit 0
fi

TARGET="${1:-test_qa_soak}"
if [[ $# -gt 0 ]]; then
    shift
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
SUPP_FILE="${REPO_ROOT}/tests/lsan.supp"
TRACE_PREFIX="/tmp/ste_profile"

for cmd in cmake heaptrack heaptrack_print; do
    if ! command -v "${cmd}" >/dev/null 2>&1; then
        echo "ERROR: Required tool '${cmd}' was not found in PATH." >&2
        if [[ "${cmd}" == "heaptrack" || "${cmd}" == "heaptrack_print" ]]; then
            echo "Install 'heaptrack' on your system before running memory profiling." >&2
        fi
        exit 1
    fi
done

resolve_target_binary() {
    local build_dir="$1"
    local target="$2"
    if [[ -x "${build_dir}/tests/${target}" ]]; then
        printf '%s\n' "${build_dir}/tests/${target}"
    elif [[ -x "${build_dir}/${target}" ]]; then
        printf '%s\n' "${build_dir}/${target}"
    else
        echo "ERROR: Executable for target '${target}' not found under '${build_dir}'." >&2
        return 1
    fi
}

echo "========================================================================"
echo "[1/4] Building and running '${TARGET}' under debug-asan (ASan/LSan/UBSan)"
echo "========================================================================"
if [[ ! -f "${REPO_ROOT}/build/debug-asan/build.ninja" ]]; then
    cmake --preset debug-asan -S "${REPO_ROOT}"
fi
cmake --build --preset debug-asan --target "${TARGET}"

ASAN_BIN="$(resolve_target_binary "${REPO_ROOT}/build/debug-asan" "${TARGET}")"

ASAN_OPTS="${ASAN_OPTIONS:-detect_leaks=1:halt_on_error=1:abort_on_error=1}"
UBSAN_OPTS="${UBSAN_OPTIONS:-print_stacktrace=1:halt_on_error=1}"
LSAN_OPTS="${LSAN_OPTIONS:-}"
if [[ -f "${SUPP_FILE}" ]]; then
    if [[ -n "${LSAN_OPTS}" ]]; then
        LSAN_OPTS="${LSAN_OPTS}:suppressions=${SUPP_FILE}"
    else
        LSAN_OPTS="suppressions=${SUPP_FILE}:print_suppressions=0"
    fi
fi

QT_QPA_PLATFORM=offscreen \
    ASAN_OPTIONS="${ASAN_OPTS}" \
    UBSAN_OPTIONS="${UBSAN_OPTS}" \
    LSAN_OPTIONS="${LSAN_OPTS}" \
    "${ASAN_BIN}" "$@"

echo
echo "========================================================================"
echo "[2/4] Building '${TARGET}' under profile (RelWithDebInfo, no sanitizers)"
echo "========================================================================"
if [[ ! -f "${REPO_ROOT}/build/profile/build.ninja" ]]; then
    cmake --preset profile -S "${REPO_ROOT}"
fi
cmake --build --preset profile --target "${TARGET}"

PROFILE_BIN="$(resolve_target_binary "${REPO_ROOT}/build/profile" "${TARGET}")"

echo
echo "========================================================================"
echo "[3/4] Capturing heaptrack trace for '${TARGET}'"
echo "========================================================================"
rm -f "${TRACE_PREFIX}.zst" "${TRACE_PREFIX}.gz" "${TRACE_PREFIX}.raw.zst" "${TRACE_PREFIX}.raw.gz"

QT_QPA_PLATFORM=offscreen \
    heaptrack --record-only -o "${TRACE_PREFIX}" "${PROFILE_BIN}" "$@"

TRACE_FILE=""
if [[ -f "${TRACE_PREFIX}.zst" ]]; then
    TRACE_FILE="${TRACE_PREFIX}.zst"
elif [[ -f "${TRACE_PREFIX}.gz" ]]; then
    TRACE_FILE="${TRACE_PREFIX}.gz"
else
    echo "ERROR: Expected heaptrack output '${TRACE_PREFIX}.zst' or '${TRACE_PREFIX}.gz' was not created." >&2
    exit 1
fi

echo
echo "========================================================================"
echo "[4/4] heaptrack_print summary (top 15 peaks, leaks, temporary)"
echo "Trace file: ${TRACE_FILE}"
echo "========================================================================"
PRINT_ARGS=(
    --print-peaks=1
    --print-leaks=1
    --print-temporary=1
    --print-allocators=0
    --peak-limit=15
    --sub-peak-limit=2
)
if [[ -f "${SUPP_FILE}" ]]; then
    PRINT_ARGS+=(--suppressions "${SUPP_FILE}")
fi

heaptrack_print "${PRINT_ARGS[@]}" "${TRACE_FILE}"
