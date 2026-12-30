# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M4.6`
- **Title:** Milestone M4 review (file-size audit, ASan/UBSan verification, manual user validation and adjustments, and explicit user confirmation before tagging `v0.4.0-alpha.1`)
- **Milestone review:** `v0.4.0-alpha.1`

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `docs/working/ROADMAP.md`
- **Header only (API contract — do NOT read `.cpp`):** `None`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `CMakePresets.json` (`debug-asan` presets)

## Scope and Deliverables
1. **File-size audit (`CONVENTIONS.md` §2.1):**
   - Run `wc -l src/*/*.h src/*/*.cpp tests/*.cpp | sort -nr | head -n 15`.
   - Record any files exceeding ~450–500 lines that combine multiple responsibilities (e.g., `src/ui/MainWindow_Session.cpp`, `src/ui/MainToolbar.cpp`, `src/ui/NoteEditor_Images.cpp`, `src/persistence/DatabaseWorker.cpp`) and schedule dedicated `refactor` task(s) in `docs/working/ROADMAP.md` before `M5.1` if warranted.
2. **ASan/UBSan verification (`debug-asan`):**
   - Run `cmake --preset debug-asan && cmake --build --preset debug-asan && ctest --preset debug-asan --output-on-failure`.
   - Any build or test failure blocks sign-off — report the exact error and stop.
3. **Manual user validation gate (no automatic tagging):**
   - Unless the user has explicitly confirmed creating tag `v0.4.0-alpha.1`, set `Status: BLOCKED` in `HANDOFF.md` with an open item listing manual checks for M4 (FTS5 search, spell check + language selector, backups, PDF/DB export, onboarding/vault lifecycle, Settings dialog: Encrypt Vault / Change Password / Lock Session / Storage controls) and asking for explicit confirmation before creating `v0.4.0-alpha.1`.
   - Only after explicit user confirmation, create the annotated tag `git tag -a v0.4.0-alpha.1 -m "Milestone M4: FTS5 search, spell check, backups, export, and settings"`, mark `M4.6` done in `ROADMAP.md`, and advance to `M5.1`.

## Files Allowed to Create/Edit
- `docs/working/ROADMAP.md`
- `docs/working/CURRENT_TASK.md`
- `docs/working/HANDOFF.md`

## Acceptance Criteria (Definition of Done)
- [ ] File-size audit completed and any warranted `refactor` subtask scheduled before `M5`.
- [ ] `debug-asan` configure, build, and full `ctest` suite pass with 0 errors and 0 sanitizer findings.
- [ ] Explicit user confirmation received before creating annotated tag `v0.4.0-alpha.1` (otherwise `HANDOFF.md` remains `BLOCKED`).
