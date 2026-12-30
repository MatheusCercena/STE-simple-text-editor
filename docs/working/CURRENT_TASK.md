# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M5.4a`
- **Title:** Extract shared `glibc` allocator tuning helper (`MemoryTuning`), wire production startup and quiescent `malloc_trim(0)` hooks, and record before/after deltas in `PERF_BASELINE.md`

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/main.cpp`, `src/persistence/DatabaseWorker.cpp`, `src/services/SpellChecker.cpp`, `tests/test_qa_soak.cpp`, `docs/working/PERF_BASELINE.md`
- **Header only (API contract — do NOT read `.cpp`):** `src/persistence/DatabaseWorker.h`, `src/persistence/SqliteConnection.h`, `src/services/SpellChecker.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/working/M5_PERF_PLAYBOOK.md` (`Global Invariants` and `## M5.4`), `docs/living/SPEC.md` (`NFR-17`, `NFR-22`), `CMakeLists.txt` (`STE_UTIL_SOURCES`), `tests/CMakeLists.txt` (`STE_CORE_TEST_TARGETS` and test registration)

## Scope and Deliverables
1. **Shared allocator tuning helper (`src/utils/MemoryTuning.h`, `src/utils/MemoryTuning.cpp`):**
   - Strictly guarded under `#if defined(__GLIBC__)` (no-op on non-glibc platforms and skipped when compiled under ASan `__SANITIZE_ADDRESS__` / `__has_feature(address_sanitizer)`).
   - Expose `configureProcessAllocator()` applying `::mallopt(M_ARENA_MAX, 2)` and `::mallopt(M_MMAP_THRESHOLD, 256 * 1024)` (respecting opt-out env var `STE_SOAK_UNBOUNDED_ARENAS` for A/B soak verification) before `QApplication` / thread-pool initialization.
   - Expose `trimProcessHeap()` calling `::malloc_trim(0)` (no-op under ASan/non-glibc) for strictly quiescent teardown/hibernation points — never on keystrokes or hot loops.
   - Register in `CMakeLists.txt` under `STE_UTIL_SOURCES`.
2. **Production & soak wiring (`src/main.cpp`, `tests/test_qa_soak.cpp`):**
   - Call `ste::configureProcessAllocator()` at startup in `src/main.cpp` (before `QApplication`) and replace the duplicated `#if defined(__GLIBC__)` `mallopt` block in `tests/test_qa_soak.cpp` with `ste::configureProcessAllocator()` so test and production share the exact same allocator policy.
   - Note: preserve `test_qa_soak`'s zero-observer-effect measurement discipline (do NOT add intermediate `malloc_trim` calls inside `test_qa_soak` checkpoints; keep `test_qa_soak`'s `STE_SOAK_UNBOUNDED_ARENAS=1` A/B toggle functional).
3. **Quiescent `malloc_trim(0)` hooks (`src/persistence/DatabaseWorker.cpp`, `src/services/SpellChecker.cpp`):**
   - Call `ste::trimProcessHeap()` at strictly quiescent transitions:
     - `DatabaseWorker::releaseMemory()` (immediately after `m_connection.releaseMemory()` on window minimize `NFR-17`, returning freed SQLite pager pages to the OS).
     - `DatabaseWorker::closeDatabase()` (after `m_connection.close()` on vault close / lock session).
     - `SpellChecker::unloadDictionary()` (after destroying the Hunspell instance when spell-check is toggled off / unloaded).
   - Confirm via `bench_performance` (`sqlite-pager` check) and `test_qa_soak` that `Private_Dirty` returns freed pages to the OS at quiescent points without introducing latency regressions.
4. **Unit test (`tests/test_memory_tuning.cpp`) & CMake registration (`tests/CMakeLists.txt`):**
   - Verify `configureProcessAllocator()` and `trimProcessHeap()` are safe, idempotent, and cleanly no-op when `STE_SOAK_UNBOUNDED_ARENAS` is set (or under ASan). Register in `tests/CMakeLists.txt` (including `STE_CORE_TEST_TARGETS`).
5. **Before/after measurement & report update (`docs/working/PERF_BASELINE.md`):**
   - Re-run `./scripts/profile_memory.sh test_qa_soak` (`debug-asan` 0 leaks/errors + `profile` `heaptrack`) and `./scripts/profile_perf.sh --skip-perf --skip-strace` (`profile` benchmarks + `test_qa_soak`).
   - Append a `Post-M5.4a Delta` subsection to `docs/working/PERF_BASELINE.md` documenting exact before/after numbers (`Private_Dirty`, `VmRSS`, `VmHWM`, SQLite pager `releaseMemory()` OS return, and `test_qa_soak` drift).

## Files Allowed to Create/Edit
- `src/utils/MemoryTuning.h`
- `src/utils/MemoryTuning.cpp`
- `src/main.cpp`
- `src/persistence/DatabaseWorker.cpp`
- `src/services/SpellChecker.cpp`
- `tests/test_qa_soak.cpp`
- `tests/test_memory_tuning.cpp`
- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `docs/working/PERF_BASELINE.md`

## Acceptance Criteria (Definition of Done)
- [ ] `src/utils/MemoryTuning.{h,cpp}` encapsulates all `#if defined(__GLIBC__)` `mallopt`/`malloc_trim` calls and is used by both `src/main.cpp` and `tests/test_qa_soak.cpp` (zero duplicated `mallopt` logic).
- [ ] Quiescent `trimProcessHeap()` is wired into `DatabaseWorker::releaseMemory()`, `DatabaseWorker::closeDatabase()`, and `SpellChecker::unloadDictionary()` only (never on keystrokes or hot paths).
- [ ] `./scripts/profile_memory.sh test_qa_soak` passes all 4 phases (`debug-asan` 0 errors/0 LSan leaks + `profile` `heaptrack`).
- [ ] `docs/working/PERF_BASELINE.md` records measured before/after `M5.4a` deltas on the `profile` preset.
- [ ] Build has 0 errors and 0 warnings; all tests pass (`ctest --preset debug --output-on-failure`).
