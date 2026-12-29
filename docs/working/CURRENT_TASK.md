# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M2.4a`
- **Title:** Implement `NoteCache` (LRU 10 pages / 15 MB) and `SessionController` (auto-save, dirty tracking, save status, hibernation hooks)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/services/NoteCache.h`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/persistence/DatabaseWorker.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-07`, `NFR-17`), `docs/living/ARCHITECTURE.md` (Section 3 & Section 4.3), `docs/living/DATA_MODEL.md` (Section 4), `CMakeLists.txt` (`STE_APP_SOURCES`, `STE_SERVICE_SOURCES`), `tests/CMakeLists.txt` (test registration block)

## Scope and Deliverables
1. Implement `NoteCache` (`src/services/NoteCache.cpp`) using an LRU (`std::list` + `std::unordered_map`) enforcing both hard caps from `DATA_MODEL.md` §4 (max **10 pages** or **15 MB**, whichever is reached first), byte-cost accounting on `html` + `plainText`, invalidation on edit/delete, and `clear()`.
2. Create `SessionController` (`src/app/SessionController.h/.cpp`, `QObject` living on the UI thread) decoupled from `MainWindow` widgets:
   - Tracks active `NodeId`, `isDirty` flag, and a `SaveState` enum (`Clean`, `Dirty`, `Saving`, `Saved`, `Error`) emitting status updates with timestamp on successful save (FR-07).
   - Holds a `NoteCache` instance for instant note switching, requests content asynchronously from `DatabaseWorker::fetchNodeContent()` on cache miss, and invalidates/updates cache entries on save and node deletion/trash.
   - Manages the single-shot or repeating 60,000 ms auto-save `QTimer` that skips cycles when `isDirty == false`, plus an explicit `flushNow()` method and `saveFailed` / `statusChanged` signals.
   - Exposes `handleMinimized()` and `handleRestored()` (NFR-17): on minimize, triggers preventive flush if dirty, pauses the auto-save timer, and invokes `DatabaseWorker::releaseMemory()` without closing the connection or clearing `NoteCache`; on restore, resumes the auto-save timer.
   - Handles `clearSession()` on database close/lock (clears `NoteCache`, resets state, stops timer).
3. Register `src/services/NoteCache.cpp` in `STE_SERVICE_SOURCES` and `src/app/SessionController.h/.cpp` in `STE_APP_SOURCES` in `CMakeLists.txt`.
4. Add unit tests `tests/test_note_cache.cpp` (LRU eviction by page count and by byte cap, update/re-insert recency, `invalidate`, `clear`) and `tests/test_session_controller.cpp` (cache hit vs. worker fetch, dirty tracking + timer skip when clean, auto-save / `flushNow()`, FR-07 status transitions, NFR-17 minimize/restore behavior), registered in `tests/CMakeLists.txt`.

## Files Allowed to Create/Edit
- `src/services/NoteCache.h`
- `src/services/NoteCache.cpp`
- `src/app/SessionController.h`
- `src/app/SessionController.cpp`
- `CMakeLists.txt`
- `tests/test_note_cache.cpp`
- `tests/test_session_controller.cpp`
- `tests/CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] `NoteCache` enforces both max-page (10) and max-byte (15 MB) LRU caps accurately with `invalidate()` and `clear()`.
- [ ] `SessionController` coordinates `NoteCache`, `isDirty` tracking, 60 s auto-save timer (skipping clean cycles), FR-07 status state transitions with timestamp, and NFR-17 minimize/restore hooks without touching widget classes.
- [ ] `tests/test_note_cache.cpp` and `tests/test_session_controller.cpp` are registered in `tests/CMakeLists.txt` and pass cleanly.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
