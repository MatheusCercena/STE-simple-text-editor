# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M5.2`
- **Title:** Implement deterministic seeded offscreen QA soak test (`tests/test_qa_soak.cpp`) with warmup + RSS/Private_Dirty plateau and leak verification

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `scripts/profile_memory.sh`, `tests/test_vault_lifecycle.cpp`, `tests/test_spell_checker.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/ui/MainWindow.h`, `src/ui/MainToolbar.h`, `src/ui/SidebarWidget.h`, `src/ui/NoteEditor.h`, `src/ui/NoteDocument.h`, `src/models/NodeTreeModel.h`, `src/models/HeadingIndex.h`, `src/app/SessionController.h`, `src/persistence/DatabaseWorker.h`, `src/persistence/DatabaseRepository.h`, `src/services/SpellChecker.h`, `src/services/NoteCache.h`, `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/working/M5_PERF_PLAYBOOK.md` (`Global Invariants` and `## M5.2`), `docs/living/SPEC.md` (`NFR-06`, `NFR-17`), `tests/CMakeLists.txt` (test registration, `QT_QPA_PLATFORM=offscreen`, and `STE_CORE_TEST_TARGETS` PCH reuse block)

## Scope and Deliverables
1. **Deterministic offscreen QA soak test (`tests/test_qa_soak.cpp`):**
   - Runs headless under `QT_QPA_PLATFORM=offscreen` against a temporary encrypted SQLCipher vault (`QTemporaryDir`).
   - Uses `std::mt19937` seeded via `STE_SOAK_SEED` (default `42`) and iteration count configurable via `STE_SOAK_ITERATIONS` (default `60`, within the 50–150 range from `M5_PERF_PLAYBOOK.md`).
   - Exercises a realistic mixed action catalog covering all 3 concurrency domains:
     - Tree CRUD: create sibling/child, rename, move/reparent, duplicate subtree, soft-delete, restore, empty trash.
     - Editing & formatting: insert text (valid + misspelled words), toggle headings H1–H3 (exercising `HeadingIndex`), Undo/Redo cycles.
     - Rapid note switching across >15 nodes to exercise `NoteCache` LRU eviction (10 pages / 15 MB cap) and `NoteDocument` image cache clearing.
     - `SpellChecker`: toggle ON, highlight block, run `suggestions()` on misspelled words, apply replacement via `QTextCursor`, toggle OFF and back ON (handle gracefully if no system dictionary is installed while asserting full behavior when a dictionary is present).
     - Search: FTS5 global searches (including accented terms) and local searches.
     - Image pipeline & lazy loading: generate synthetic `QImage`s (small transparent + large 1920x1080 color), insert, resize, scroll `QScrollBar`, switch away to verify decoded bitmap eviction.
     - Light hibernation (`NFR-17`): dispatch `QWindowStateChangeEvent` minimize/restore cycles.
   - Cleanly drains `DatabaseWorker`, `QThreadPool`, and `deleteLater()` queues via `QSignalSpy` + `QCoreApplication::processEvents()` at batch boundaries.
   - Runs 2–3 warmup passes executing all action categories before recording baseline metrics, then logs `/proc/self/status` (`VmRSS`, `VmHWM`), `/proc/self/smaps_rollup` (`Private_Dirty`), and `QObject` child counts under `MainWindow`/`NoteEditor` at fixed intervals.
   - Enforces pass/fail assertions:
     - Fails (`QFAIL`) if net post-warmup `Private_Dirty` / `VmRSS` grows beyond the plateau threshold (> 3 MB net drift between early post-warmup checkpoint and final iteration; allow sanitizer overhead only under `__SANITIZE_ADDRESS__` if needed while still asserting strict plateau in non-ASan runs).
     - Fails if `QObject` child counts grow monotonically across completed cycles.
     - Fails on any `operationFailed` / DB integrity error.
2. **CMake test registration (`tests/CMakeLists.txt`):**
   - Register `test_qa_soak` with `QT_QPA_PLATFORM=offscreen` and include it in `STE_CORE_TEST_TARGETS` for PCH reuse.
3. **Verification:**
   - Verify `test_qa_soak` passes under `debug`, `debug-asan`, and `./scripts/profile_memory.sh test_qa_soak`.

## Files Allowed to Create/Edit
- `tests/test_qa_soak.cpp`
- `tests/CMakeLists.txt`
- `tests/lsan.supp` *(only if a proven false-positive external system library leak surfaces; never suppress `ste::*`)*

## Acceptance Criteria (Definition of Done)
- [ ] `tests/test_qa_soak.cpp` deterministically executes all listed mixed UI/worker/image/spell/hibernation actions using `STE_SOAK_SEED` (default `42`) with warmup + plateau logging (`VmRSS`, `VmHWM`, `Private_Dirty`, `QObject` counts).
- [ ] Post-warmup memory plateau, bounded `QObject` count, and zero `operationFailed` / DB integrity errors are asserted and pass.
- [ ] `./scripts/profile_memory.sh test_qa_soak` passes both `debug-asan` and `profile` + `heaptrack_print` phases cleanly.
- [ ] Build has 0 errors and 0 warnings; all tests pass (`ctest --preset debug --output-on-failure`).
