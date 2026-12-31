# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M5.5`
- **Title:** Milestone M5 review gate (`v0.5.0-beta.1`) — file-size audit, full `debug` / `debug-asan` / `release` verification, manual KDE Plasma validation gate, and M5 doc archival
- **Milestone review:** `v0.5.0-beta.1`

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `docs/working/ROADMAP.md`, `CMakePresets.json`
- **Header only (API contract — do NOT read `.cpp`):** None
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/working/M5_PERF_PLAYBOOK.md` (`Global Invariants` and `## M5.5`), `docs/working/PERF_BASELINE.md` (`## 8.`–`## 10.`), `docs/living/SPEC.md` (`NFR-01`, `NFR-12`, `NFR-17`, `NFR-22`)

## Scope and Deliverables
1. **File-size & modularity audit (`wc -l src/*/*.h src/*/*.cpp tests/*.cpp | sort -nr | head -n 15`):**
   - Audit production files against `docs/living/CONVENTIONS.md` §2.1 (~200–450 target range; refactor when >450–500 lines with mixed responsibilities and upcoming edits).
   - Schedule any required `refactor` subtask into `ROADMAP.md` ahead of `M6.1` (note: `MainWindow_Session.cpp`, `MainToolbar.cpp`, `NoteEditor_Images.cpp`, `NoteEditor.cpp`, `DatabaseWorker.cpp`, `MainWindow.cpp` will be touched or near `M6.1` wiring).
2. **Full verification matrix (`debug`, `debug-asan`, and `release` presets):**
   - Configure, build, and run the full sequential test suite (`ctest --output-on-failure`) across `debug`, `debug-asan` (0 ASan/UBSan/LSan errors/leaks), and `release` (0 errors, 0 warnings in project code).
   - Verify `clang-format` cleanliness and zero direct `malloc_trim`/`mallopt`/`<malloc.h>` outside `src/utils/MemoryTuning.cpp`.
3. **Manual graphical validation & explicit tagging gate (no automatic `git tag`):**
   - Unless the user has already explicitly confirmed in this turn that `v0.5.0-beta.1` may be created, **do NOT run `git tag`** — set `Status: BLOCKED` in `HANDOFF.md` with clear manual KDE Plasma / Wayland validation instructions on the `release` binary (idle/minimized `Private_Dirty` & `VmRSS`, clipboard image paste, spell-check toggle + context menu, `intel_gpu_top` / `drm-` fd check, zero UI animations) and ask the user to confirm creating `v0.5.0-beta.1`.
4. **Post-confirmation archival & tagging (only after explicit user confirmation):**
   - Move `docs/working/M5_PERF_PLAYBOOK.md` and `docs/working/PERF_BASELINE.md` into `docs/working/archive/`.
   - Create annotated tag `git tag -a v0.5.0-beta.1 -m "Milestone M5: Performance, Memory Optimization & QA Stress Testing"`, check off `M5.5` in `ROADMAP.md`, and advance `CURRENT_TASK.md` / `HANDOFF.md` to `M6`.

## Files Allowed to Create/Edit
- `docs/working/ROADMAP.md`
- `docs/working/CURRENT_TASK.md`
- `docs/working/HANDOFF.md`
- `docs/working/archive/M5_PERF_PLAYBOOK.md` *(move from `docs/working/` only upon confirmed sign-off)*
- `docs/working/archive/PERF_BASELINE.md` *(move from `docs/working/` only upon confirmed sign-off)*

## Acceptance Criteria (Definition of Done)
- [ ] File-size audit completed and any needed pre-`M6` refactor decision recorded in `ROADMAP.md` / `HANDOFF.md`.
- [ ] `debug`, `debug-asan`, and `release` presets all configure, build with 0 errors and 0 warnings in project code, and pass 100% of sequential `ctest` tests (0 ASan/UBSan/LSan errors or leaks).
- [ ] `v0.5.0-beta.1` is tagged ONLY after explicit user confirmation following manual KDE Plasma / Wayland validation.
- [ ] Upon confirmation, `M5_PERF_PLAYBOOK.md` and `PERF_BASELINE.md` are archived into `docs/working/archive/` and working docs advance cleanly to `M6`.
