# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M2.5b`
- **Title:** Implement curated special-character picker (FR-16, 150–200 symbols) in `MainToolbar` and `NoteEditor` with offscreen tests
- **Milestone end:** `v0.2.0-alpha.1`

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/MainToolbar.h`, `src/ui/MainToolbar.cpp`, `src/ui/MainToolbar_Sections.cpp`, `src/ui/MainToolbar_Icons.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/ui/NoteEditor.h`, `src/ui/NoteDocument.h`, `src/ui/SidebarWidget.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-16`), `CMakeLists.txt` (`STE_UI_SOURCES`), `tests/CMakeLists.txt` (test registration blocks)

## Scope and Deliverables
1. Create a lightweight, dark-themed (`#000000`, zero animations) curated special-character picker component (`src/ui/SpecialCharPicker.h` and `src/ui/SpecialCharPicker.cpp`):
   - Provide a static compile-time curated table containing strictly **150 to 200** useful special characters grouped into clear categories (e.g., Arrows, Math, Bullets & Lists, Typography & Punctuation, Currency, Greek & Logic, Checks & Symbols), with zero full Unicode map loading.
   - Expose static helpers for testing/introspection (`curatedCharacters()`, `categories()`, `characterCount()`) and emit `void characterSelected(const QString& ch);` when a character button is clicked/activated.
   - Use pure-black styling (`#000000` background, `#FFFFFF` foreground, subtle `#222222` hover/selection) and accessible names/tooltips; register in `STE_UI_SOURCES` in `CMakeLists.txt`.
2. Add a discreet Special Character button (e.g., `Ω` or `±` vector/crisp icon) to `MainToolbar` (opening `SpecialCharPicker` as a lightweight `QMenu` popup / widget action) and emit `void specialCharacterSelected(const QString& ch);`.
   - Expose `QToolButton* specialCharButton() const noexcept;` (or action accessor) and `SpecialCharPicker* specialCharPicker() const noexcept;` for clean wiring and tests.
   - Wire `MainToolbar::specialCharacterSelected` in `MainWindow` to insert the character at the active cursor position in `NoteEditor` (focusing `NoteEditor` and recording a normal undoable text edit).
3. Add headless offscreen unit & widget tests in `tests/test_special_char_picker.cpp` (registered in `tests/CMakeLists.txt` with `QT_QPA_PLATFORM=offscreen`):
   - Curated symbol count is strictly within `[150, 200]`, all entries non-empty and unique, organized across multiple non-empty categories.
   - Clicking a symbol emits `characterSelected` with the exact symbol; popup closes cleanly after selection.
   - End-to-end `MainWindow` wiring inserts the selected symbol into `NoteEditor` at the current cursor position and supports Undo.
   - Dark theme (`#000000`) and zero UI animations preserved.

## Files Allowed to Create/Edit
- `src/ui/SpecialCharPicker.h`
- `src/ui/SpecialCharPicker.cpp`
- `src/ui/MainToolbar.h`
- `src/ui/MainToolbar.cpp`
- `src/ui/MainToolbar_Sections.cpp`
- `src/ui/MainToolbar_Icons.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `CMakeLists.txt`
- `tests/test_special_char_picker.cpp`
- `tests/CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] Curated special-character set contains strictly 150–200 unique, useful symbols grouped by category, without loading full Unicode maps.
- [ ] `SpecialCharPicker` uses pure-black `#000000` styling with zero animations and emits `characterSelected(const QString&)`.
- [ ] `MainToolbar` exposes the picker button/popup and `MainWindow` inserts selected symbols at the `NoteEditor` cursor with Undo support.
- [ ] `tests/test_special_char_picker.cpp` passes headless (`QT_QPA_PLATFORM=offscreen`).
- [ ] Build has 0 errors and 0 warnings; all tests pass.
- [ ] Milestone end: run `debug-asan` preset (if present) and file-size audit before tagging `v0.2.0-alpha.1`.
