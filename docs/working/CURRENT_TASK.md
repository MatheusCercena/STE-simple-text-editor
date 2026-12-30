# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M5.3`
- **Title:** Implement native C++20/Qt6 microbenchmarks, `perf`/`strace`/SQLite pager profiling (`NFR-22`), and capture baseline report (`docs/working/PERF_BASELINE.md`)

## Environment & Constraints (Confirmed Ready)
- **Installed tools:** `perf`, `strace`, `radeontop`, and `heaptrack` are already installed on this machine, and `kernel.perf_event_paranoid=0` is active (user-space `perf record` works without `sudo`).
- **No Google Benchmark:** Do **NOT** add Google Benchmark as a dependency. Implement all microbenchmarks natively using C++20 (`std::chrono::steady_clock`) + Qt6 to keep `CMakeLists.txt` lean with zero extra dependencies.
- **No production optimizations yet:** Do **NOT** apply `M5.4` optimizations (such as `mallopt(M_ARENA_MAX, 2)` or `NoteEditor::m_lastNormalizedImage` changes) during `M5.3` so `docs/working/PERF_BASELINE.md` captures the true unoptimized production baseline.
- **Profiler/sanitizer invariant (`M5_PERF_PLAYBOOK.md`):** Run all automated benchmarks, `perf`, and `strace` captures strictly on the `profile` preset (`-O2 -g -fno-omit-frame-pointer`, NO sanitizers).

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `scripts/profile_memory.sh`, `src/persistence/SqliteConnection.h`, `src/persistence/SqliteConnection.cpp`, `tests/test_qa_soak.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/persistence/DatabaseRepository.h`, `src/persistence/DatabaseWorker.h`, `src/models/NodeTreeModel.h`, `src/services/ImagePipeline.h`, `src/app/SessionController.h`, `src/ui/MainWindow.h`, `src/utils/SecureBuffer.h`, `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/working/M5_PERF_PLAYBOOK.md` (`Global Invariants` and `## M5.3`), `docs/living/SPEC.md` (`NFR-01`, `NFR-05`, `NFR-17`, `NFR-22`), `tests/CMakeLists.txt` (test/executable registration, `QT_QPA_PLATFORM=offscreen`, and `STE_CORE_TEST_TARGETS` PCH reuse block)

## Scope and Deliverables
1. **SQLite pager cache metric accessor (`src/persistence/SqliteConnection.h` / `.cpp`, if not already exposed):**
   - Add a lightweight read-only method (e.g., `cacheUsedBytes()`) querying `sqlite3_db_status(m_db, SQLITE_DBSTATUS_CACHE_USED, &cur, &hiw, 0)` so benchmarks/tests can measure pager RAM before and after `releaseMemory()` (`NFR-17`, `NFR-22`). Add a unit assertion in `tests/test_sqlite_connection.cpp` if added.
2. **Native C++20/Qt6 microbenchmark executable (`tests/bench_performance.cpp`):**
   - Built cleanly under `debug` and `profile` presets with zero new dependencies (`std::chrono::steady_clock` + Qt6). Supports `STE_BENCH_QUICK=1` for fast CTest smoke verification and full `10,000+` node runs by default, plus CLI/env mode selection (e.g., idle-window and single-autosave modes for `strace`, and a `perf`-friendly workload mode).
   - Measures and reports structured statistics (median / p95 / min / max + `/proc/self/smaps_rollup` `Private_Dirty` + `/proc/self/status` `VmRSS`) for:
     - **10,000+ node encrypted SQLCipher vault:** KDF open time, `DatabaseRepository::loadAllActiveNodes()`, `NodeTreeModel::resetFromMetadata()`, and `Private_Dirty` RAM delta.
     - **FTS5 search latency** over the 10,000+ node vault: rare term, high-match/common term, and accented/diacritic term (`unicode61 remove_diacritics 2`).
     - **`ImagePipeline`:** encode latency + output byte size for (a) small `<600px` near-lossless, (b) `2560x1440` downscaled lossy (`use_sharp_yuv=1`), (c) transparent dark image (`needsWhiteBackground`), plus `decodeWebP()` latency.
     - **Cold startup time:** launch-to-ready `MainWindow` latency under `QT_QPA_PLATFORM=offscreen`.
     - **SQLite pager memory (`NFR-17`):** `sqlite3_db_status(..., SQLITE_DBSTATUS_CACHE_USED, ...)` before vs. after `releaseMemory()`.
3. **CLI profiling & benchmark runner (`scripts/profile_perf.sh`):**
   - Builds `bench_performance` (and `simple-text-editor` if used for startup/idle checks) on the `profile` preset (`-O2 -g -fno-omit-frame-pointer`, no sanitizers).
   - Runs the full `10,000+` node `bench_performance` suite under `QT_QPA_PLATFORM=offscreen`.
   - Captures `test_qa_soak` on the `profile` preset in **both** modes — with `STE_SOAK_UNBOUNDED_ARENAS=1` (faithful to current unoptimized production `glibc` behavior, which does not yet call `mallopt`) and in the default 2-arena mode — recording both side by side in `docs/working/PERF_BASELINE.md`.
   - Captures Main Thread CPU hotspots via `perf record -F 999 -g --call-graph fp` (falling back to `--call-graph dwarf` only if frame-pointer stacks are truncated across Qt frames) and prints `perf report --stdio --no-children --percent-limit 1`.
   - Captures disk I/O syscalls via `strace -f -e trace=write,pwrite64,fsync,fdatasync -c` to prove **0** database writes/fsyncs during a 2-minute idle window (`NFR-05`) and count writes/`fsync`s during a single edited auto-save cycle.
4. **CMake registration (`tests/CMakeLists.txt`):**
   - Register `bench_performance` (linking `ste_core` + `Qt6::Test`, included in `STE_CORE_TEST_TARGETS` for PCH reuse) and register a fast CTest smoke run with `QT_QPA_PLATFORM=offscreen` and `STE_BENCH_QUICK=1`.
5. **Baseline report (`docs/working/PERF_BASELINE.md`) + manual `radeontop` handoff:**
   - Record commit hash, compiler/flags, hardware summary, `test_qa_soak` baseline on the `profile` preset in **both** `STE_SOAK_UNBOUNDED_ARENAS=1` (real current production behavior) and default 2-arena mode (plus the `NoteEditor::m_lastNormalizedImage` finding), and all automated `M5.3` tables (`bench_performance`, `perf report`, `strace` idle + auto-save counts, and `sqlite3_db_status`).
   - Explicitly document OS page-cache condition (**warm** vs. **cold**) for every disk benchmark.
   - Include a clearly marked **Pending Manual Validation: KDE Plasma / Wayland VRAM & GTT (`radeontop`)** section in `docs/working/PERF_BASELINE.md` (since real compositor VRAM measurement requires an active graphical KDE Plasma/Wayland session and `sudo`). At the end of `M5.3`, print the exact manual commands for the user to run and paste the output back.

## Files Allowed to Create/Edit
- `src/persistence/SqliteConnection.h` *(only if read-only `sqlite3_db_status` accessor is needed)*
- `src/persistence/SqliteConnection.cpp` *(only if read-only `sqlite3_db_status` accessor is needed)*
- `tests/test_sqlite_connection.cpp` *(only if testing the new `SqliteConnection` accessor)*
- `tests/bench_performance.cpp`
- `scripts/profile_perf.sh`
- `tests/CMakeLists.txt`
- `docs/working/PERF_BASELINE.md`

## Acceptance Criteria (Definition of Done)
- [ ] `bench_performance` builds with zero extra dependencies (no Google Benchmark) and runs on the `profile` preset measuring 10,000+ node vault open/load/`NodeTreeModel` reset + `Private_Dirty`, FTS5 rare/common/accented latency, `ImagePipeline` encode/decode profiles, cold startup time, and `sqlite3_db_status(SQLITE_DBSTATUS_CACHE_USED)` before/after `releaseMemory()`.
- [ ] `perf record -F 999 -g --call-graph fp` + `perf report --stdio --no-children --percent-limit 1` runs on the `profile` preset and maps Main Thread CPU hotspots.
- [ ] `strace -f -e trace=write,pwrite64,fsync,fdatasync -c` proves 0 DB writes/fsyncs during an idle window (`NFR-05`) and counts writes/`fsync`s for a single edited auto-save cycle.
- [ ] `docs/working/PERF_BASELINE.md` records all automated baseline tables (including `test_qa_soak` under both `STE_SOAK_UNBOUNDED_ARENAS=1` and default 2-arena mode) with explicit warm/cold page-cache annotations and a pending manual KDE Plasma/Wayland `radeontop` VRAM section (with exact commands printed in the final report).
- [ ] Build has 0 errors and 0 warnings; all tests pass (`ctest --preset debug --output-on-failure`).
