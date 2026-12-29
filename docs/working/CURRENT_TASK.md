# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M2.5a`
- **Title:** Implement `HeadingIndex` (300 ms debounce, lower half of the sidebar, FR-17) and wire heading navigation to `NoteEditor`

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/models/HeadingIndex.h`, `src/ui/SidebarWidget.h`, `src/ui/SidebarWidget.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/ui/NoteEditor.h`, `src/ui/NoteDocument.h`, `src/app/SessionController.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-17`), `docs/living/ARCHITECTURE.md` (`HeadingIndex`, `300 ms`), `CMakeLists.txt` (`STE_MODEL_SOURCES`), `tests/CMakeLists.txt` (test registration blocks)

## Scope and Deliverables
1. Implement `src/models/HeadingIndex.cpp` matching the existing contract in `src/models/HeadingIndex.h` (pure model helper, no `QObject`):
   - `rebuildFromDocument(const QTextDocument& doc)` scans text blocks in order, collects blocks whose `QTextBlockFormat::headingLevel()` is in `[1, 3]` with non-empty trimmed text as `HeadingEntry{blockNumber, level, text}`, and replaces internal entries.
   - `entries()` returns `const std::vector<HeadingEntry>&`, `empty()` returns `bool`.
   - Register `src/models/HeadingIndex.cpp` in `STE_MODEL_SOURCES` in `CMakeLists.txt`.
2. Populate the lower half of `SidebarWidget` (`headingIndexContainer()`) with a dark-themed (`#000000`) `QListWidget` (no animations, clean indentation by heading level H1/H2/H3, subtle empty state or empty list) and a 300 ms single-shot `QTimer` debounce:
   - Add APIs to `SidebarWidget`:
     - `QListWidget* headingListWidget() const noexcept;`
     - `const HeadingIndex& headingIndex() const noexcept;`
     - `void scheduleHeadingIndexRebuild(const QTextDocument* doc);` (restarts 300 ms timer)
     - `void rebuildHeadingIndexNow(const QTextDocument* doc);` (stops timer, rebuilds immediately)
     - `void clearHeadingIndex();` (stops timer, clears entries and list)
   - Emit `void headingActivated(int blockNumber);` when a heading item is clicked or activated (Enter).
   - Keep `SidebarWidget.cpp` focused and well-organized; guard against null/dangling `QTextDocument` via `QPointer<const QTextDocument>`.
3. Wire `MainWindow` minimally:
   - Connect `NoteEditor::noteDocument()->contentsChanged` to `SidebarWidget::scheduleHeadingIndexRebuild(editor->noteDocument())` (only when a note is active, or clear when none is loaded).
   - Trigger immediate rebuild when a note finishes loading / switching into the editor, and clear on empty/locked state.
   - Connect `SidebarWidget::headingActivated` to `NoteEditor::jumpToBlock` (and focus editor if helpful).
4. Add headless offscreen unit & widget tests in `tests/test_heading_index.cpp` (registered in `tests/CMakeLists.txt` with `QT_QPA_PLATFORM=offscreen`):
   - `HeadingIndex` extraction for H1/H2/H3, ignoring Normal (`level == 0`) and blank/whitespace-only headings, preserving block order, updating after edits/clear.
   - `SidebarWidget` 300 ms debounce coalescing, immediate rebuild, clear, H1/H2/H3 visual indentation, and `headingActivated(blockNumber)` signal emission.
   - End-to-end `MainWindow` / `NoteEditor` wiring verifying activating a heading calls `jumpToBlock` and moves the editor cursor to the matching block.

## Files Allowed to Create/Edit
- `src/models/HeadingIndex.h`
- `src/models/HeadingIndex.cpp`
- `src/ui/SidebarWidget.h`
- `src/ui/SidebarWidget.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `CMakeLists.txt`
- `tests/test_heading_index.cpp`
- `tests/CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] `HeadingIndex` extracts H1–H3 entries accurately from any `QTextDocument` and ignores Normal/empty blocks.
- [ ] `SidebarWidget` displays the heading index in its lower pane with dark styling, zero animations, 300 ms debounced rebuild, and emits `headingActivated(int blockNumber)`.
- [ ] `MainWindow` keeps the heading index synced with the active `NoteEditor` document (debounced on edits, immediate on load/switch, cleared when empty) and jumps to the selected heading block via `NoteEditor::jumpToBlock`.
- [ ] `tests/test_heading_index.cpp` passes headless (`QT_QPA_PLATFORM=offscreen`).
- [ ] Build has 0 errors and 0 warnings; all tests pass.
