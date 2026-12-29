# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M2.2`
- **Title:** Implement `NoteEditor` + `NoteDocument` (1.25x line spacing, bundled fonts FR-14, zoom 50–200%, page-scoped Undo/Redo)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/NoteDocument.h`, `src/ui/NoteEditor.h`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`, `tests/test_main_layout.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/ui/MainToolbar.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-13`, `FR-14`, `NFR-18`, `NFR-21`), `docs/living/ARCHITECTURE.md` (sections 2 and 5.4), `CMakeLists.txt` (`STE_CORE_SOURCES` block), `tests/CMakeLists.txt` (test target registration block)

## Scope and Deliverables
1. Implement `src/ui/NoteDocument.h/.cpp` and register in `CMakeLists.txt`:
   - Enforce default 1.25x proportional line spacing (`kDefaultLineHeightPercent = 125`, NFR-21) on document blocks.
   - Maintain an image cache limit API (`setImageCacheLimitBytes`, `clearImageCache`, `registerDecodedImage`, `registerPendingImage`) and strict `loadResource()` allowing only `db://img/...` (blocking `http`, `https`, `file`, and any other external scheme per NFR-18).
   - Keep page-scoped Undo/Redo history isolated per `NoteDocument` instance (FR-13).
2. Implement `src/ui/NoteEditor.h/.cpp` and register in `CMakeLists.txt`:
   - Subclass `QTextEdit` using `NoteDocument`, pure-black `#000000` background with high-contrast text (FR-04), and zero animations (ADR 0005).
   - Support bundled fonts curated per FR-14 *(exact font families, files, and default family/size pending user decision in `HANDOFF.md`)*.
   - Support `setZoomPercent(int percent)` clamped to `50..200` (with `zoomPercent()` accessor and `zoomPercentChanged(int)` signal) and `jumpToBlock(int blockNumber)`.
   - Keep Undo/Redo (`Ctrl+Z` / `Ctrl+Y`) scoped strictly to the active editor document (excluding sidebar tree hierarchy).
   - Provide safe stub overrides for `insertFromMimeData`, mouse handlers, `paintEvent`, `contextMenuEvent`, and `triggerVisibleImagesLoad` ready for M2.3/M3.x.
3. Replace `m_editorPlaceholder` in `MainWindow` with `NoteEditor` (keeping `objectName` compatibility or updating `test_main_layout.cpp`).
4. Add unit/widget tests in `tests/test_note_editor.cpp` (`QT_QPA_PLATFORM=offscreen`) covering:
   - Strict `db://img/...` filtering in `NoteDocument::loadResource()` (rejecting external schemes).
   - Default 1.25x proportional line spacing (`NFR-21`).
   - Zoom clamping to `50..200%`.
   - Page-scoped Undo/Redo isolated from sidebar tree operations.
   - Curated font registration/selection per confirmed FR-14 decision.

## Files Allowed to Create/Edit
- `CMakeLists.txt`
- `src/ui/NoteDocument.h`
- `src/ui/NoteDocument.cpp`
- `src/ui/NoteEditor.h`
- `src/ui/NoteEditor.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `tests/CMakeLists.txt`
- `tests/test_note_editor.cpp`
- `tests/test_main_layout.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `NoteDocument` enforces 1.25x default line spacing and blocks all non-`db://img/...` schemes in `loadResource()`.
- [ ] `NoteEditor` mounts inside `MainWindow`, uses pure-black `#000000` theme, clamps zoom to `50..200%`, and keeps Undo/Redo scoped to the current page.
- [ ] FR-14 curated font decision is recorded and applied (bundled fonts or agreed fallback).
- [ ] Build has 0 errors and 0 warnings; all tests pass.
