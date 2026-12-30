# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M5.3`
- **Title:** Implement automated microbenchmarks, I/O & SQLite pager profiling (`NFR-22`), and capture baseline report (`docs/working/PERF_BASELINE.md`)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `scripts/profile_memory.sh`, `src/persistence/SqliteConnection.h`, `src/persistence/SqliteConnection.cpp`, `tests/test_qa_soak.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/persistence/DatabaseRepository.h`, `src/persistence/DatabaseWorker.h`, `src/models/NodeTreeModel.h`, `src/services/ImagePipeline.h`, `src/app/SessionController.h`, `src/ui/MainWindow.h`, `src/utils/SecureBuffer.h`, `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/working/M5_PERF_PLAYBOOK.md` (`Global Invariants` and `## M5.3`), `docs/living/SPEC.md` (`NFR-01`, `NFR-05`, `NFR-17`, `NFR-22`), `tests/CMakeLists.txt` (test/executable registration, `QT_QPA_PLATFORM=offscreen`, and `STE_CORE_TEST_TARGETS` PCH reuse block)

## Scope and Deliverables
1. **SQLite pager cache metric helper (`src/persistence/SqliteConnection.h` / `.cpp`, if not already exposed):**
   - Expose a lightweight read-only method (e.g., `cacheUsedBytes()`) querying `sqlite3_db_status(m_db, SQLITE_DBSTATUS_CACHE_USED, &cur, &hiw, 0)` so benchmarks and tests can measure pager RAM before/after `releaseMemory()` (`NFR-17`, `NFR-22`). Add a quick assertion in `tests/test_sqlite_connection.cpp` if added.
2. **Automated microbenchmark suite (`tests/bench_performance.cpp`):**
   - Self-contained C++20/Qt6 benchmark executable (no external Google Benchmark dependency required) built cleanly under both `debug` and `profile` presets, supporting `STE_BENCH_QUICK=1` for fast CTest smoke verification and full `10,000+` node runs by default.
   - Measures and prints structured tables (median / p95 / min / max + `/proc/self/smaps_rollup` `Private_Dirty` + `VmRSS`) for:
     - **10,000+ node encrypted SQLCipher vault:** KDF open time, `DatabaseRepository::loadAllActiveNodes()`, `NodeTreeModel::resetFromMetadata()`, and `Private_Dirty` RAM delta (documenting warm vs. cold page-cache conditions).
     - **FTS5 search latency** over the 10,000+ node vault: rare term, high-match term, and accented/diacritic term (`unicode61 remove_diacritics 2`).
     - **`ImagePipeline`:** encode latency + output byte size for (a) small `<600px` near-lossless, (b) `2560x1440` downscaled lossy (`use_sharp_yuv=1`), (c) transparent dark image (`needsWhiteBackground`), plus `decodeWebP()` latency.
     - **Cold startup time:** launch-to-ready `MainWindow` latency under `QT_QPA_PLATFORM=offscreen`.
     - **SQLite pager & Disk I/O (`NFR-05`, `NFR-17`):** `sqlite3_db_status(SQLITE_DBSTATUS_CACHE_USED)` before vs. after `releaseMemory()`, plus `/proc/self/io` write/syscall delta verifying zero DB writes during an idle window vs. a single edited auto-save cycle.
3. **CLI profiling wrapper (`scripts/profile_perf.sh`):**
   - Builds and runs `bench_performance` on the `profile` preset (`-O2 -g -fno-omit-frame-pointer`, no sanitizers).
   - If `perf` is installed, captures `perf record -F 999 -g --call-graph fp` (or `dwarf`) and prints `perf report --stdio --no-children --percent-limit 1`; if `strace` is installed, captures `strace -f -e trace=write,pwrite64,fsync,fdatasync -c` for idle vs. auto-save verification; when optional host tools (`perf`, `strace`, `radeontop`) are missing, logs exact Arch install/manual commands without aborting the benchmark pipeline.
4. **CMake registration (`tests/CMakeLists.txt`):**
   - Register `bench_performance` (linking `ste_core` + `Qt6::Test`, included in `STE_CORE_TEST_TARGETS`) and register a fast CTest smoke run (`STE_BENCH_QUICK=1`, `QT_QPA_PLATFORM=offscreen`).
5. **Baseline report (`docs/working/PERF_BASELINE.md`):**
   - Record commit hash, compiler/flags, hardware summary, `M5.2` soak baseline (including the empirical `glibc` arena retention finding: `34.1 MB` with `M_ARENA_MAX=2` vs. `59.2–67.6 MB` default + `NoteEditor::m_lastNormalizedImage` 8.3 MB retention), all `M5.3` benchmark tables, `perf`/`strace` output (if installed), and a manual KDE Plasma `radeontop` VRAM validation checklist/slot.

## Files Allowed to Create/Edit
- `src/persistence/SqliteConnection.h` *(only if read-only `sqlite3_db_status` accessor is needed)*
- `src/persistence/SqliteConnection.cpp` *(only if read-only `sqlite3_db_status` accessor is needed)*
- `tests/test_sqlite_connection.cpp` *(only if testing the new `SqliteConnection` accessor)*
- `tests/bench_performance.cpp`
- `scripts/profile_perf.sh`
- `tests/CMakeLists.txt`
- `docs/working/PERF_BASELINE.md`

## Acceptance Criteria (Definition of Done)
- [ ] `bench_performance` runs cleanly on the `profile` preset against a 10,000+ node encrypted vault and measures tree load/model reset, FTS5 searches (rare/high-match/accented), `ImagePipeline` encode/decode, cold startup, `sqlite3_db_status` before/after `releaseMemory()`, and idle vs. auto-save I/O.
- [ ] `scripts/profile_perf.sh` executes the `profile` benchmark cleanly and runs `perf`/`strace` when installed (or reports exact commands cleanly when absent).
- [ ] `docs/working/PERF_BASELINE.md` records reproducible baseline tables (hardware, compiler/flags, commit hash, M5.2 soak metrics, M5.3 microbenchmarks, and manual `radeontop` slot).
- [ ] Build has 0 errors and 0 warnings; all tests pass (`ctest --preset debug --output-on-failure`).
