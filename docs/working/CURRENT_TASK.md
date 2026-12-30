# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M4.1`
- **Title:** Implement integrated toolbar search (150–200 ms debounce, current node vs. all nodes via FTS5, next/previous buttons, FR-20)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/MainToolbar.h`, `src/ui/MainToolbar_Sections.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`, `src/ui/MainWindow_Session.cpp`, `src/ui/MainWindow_Worker.cpp`, `src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/persistence/DatabaseWorker.h`, `src/app/SessionController.h`, `src/ui/SidebarWidget.h`, `src/models/NodeTreeModel.h`, `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-20`, `NFR-08`, `NFR-10`), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **Integrated Toolbar Search Controls (`src/ui/MainToolbar.h`, `src/ui/MainToolbar_Sections.cpp`):**
   - Add a compact search section to `MainToolbar` with:
     - `QLineEdit` search input (accessible via `Ctrl+F` shortcut from `MainWindow`/`MainToolbar`, `Esc` clears/returns focus to editor) with a 150–200 ms debounce timer.
     - Quick scope toggle button/selector switching between `Current Node` and `All Nodes` (`SearchScope` enum).
     - Dynamically shown `Previous` and `Next` navigation buttons plus a discreet match counter label (e.g. `1 / 5` or `0 / 0`) visible only when a non-empty search query is active.
   - Emit clean signals (`searchQueryChanged(QString query, SearchScope scope)`, `searchNextRequested()`, `searchPreviousRequested()`, `searchCleared()`).
2. **In-Document Match Highlighting & Navigation (`src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`):**
   - Add search highlight APIs on `NoteEditor` using `QTextEdit::setExtraSelections()` (preserving document Undo/Redo history and never mutating the underlying `QTextDocument` HTML):
     - `int setSearchQuery(const QString& query)` — finds case-insensitive matches across the active document, highlights all matches (with distinct emphasis on the active match), scrolls to the first match, and returns the match count.
     - `bool nextSearchMatch()`, `bool previousSearchMatch()`, `void clearSearchHighlights()`, `int currentSearchMatchIndex() const`, `int searchMatchCount() const`.
3. **Current-Node vs. All-Nodes (FTS5) Search Wiring (`src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`, `src/ui/MainWindow_Session.cpp`, `src/ui/MainWindow_Worker.cpp`):**
   - Connect `MainToolbar` search signals and `Ctrl+F` shortcut in `MainWindow`.
   - In `Current Node` scope: search the active `NoteEditor` directly (and match against the active node's title if applicable), updating match counter (`current / total`) and navigating via `Next`/`Previous`.
   - In `All Nodes` scope: invoke `DatabaseWorker::searchGlobal(query)` asynchronously (`Qt::QueuedConnection`) and handle `DatabaseWorker::searchResultsReady(std::vector<SearchHit>)`:
     - Maintain the ordered list of matching `SearchHit`s; navigating `Next`/`Previous` cycles across matching nodes (and in-node matches when jumping into a node), selecting the matching node in `SidebarWidget` / `SessionController`, and re-applying `NoteEditor::setSearchQuery(query)` once the target note content loads.
   - Clearing the search query clears highlights, resets global search state, and hides the dynamic `Next`/`Previous` controls.
4. **Headless tests (`tests/test_search.cpp`, `tests/CMakeLists.txt`):**
   - Register `test_search` with `QT_QPA_PLATFORM=offscreen`.
   - Test `MainToolbar` search debounce, scope toggle, and dynamic visibility of `Next`/`Previous` buttons.
   - Test `NoteEditor` extra-selection match highlighting, `nextSearchMatch()` / `previousSearchMatch()` wrap-around, and zero mutation of `toLogicalHtml()` / undo stack.
   - Test `MainWindow` end-to-end `Current Node` and `All Nodes` (FTS5 via `DatabaseWorker`) search navigation across multiple encrypted nodes.

## Files Allowed to Create/Edit
- `src/ui/MainToolbar.h`
- `src/ui/MainToolbar_Sections.cpp`
- `src/ui/NoteEditor.h`
- `src/ui/NoteEditor.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `src/ui/MainWindow_Session.cpp`
- `src/ui/MainWindow_Worker.cpp`
- `tests/CMakeLists.txt`
- `tests/test_search.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `MainToolbar` exposes a debounced (150–200 ms) search field, `Current Node` / `All Nodes` scope switch, and dynamically visible `Next` / `Previous` + counter controls (FR-20).
- [ ] `NoteEditor` highlights and navigates matches via `ExtraSelection` without modifying document HTML or Undo/Redo history.
- [ ] `All Nodes` search runs asynchronously via `DatabaseWorker::searchGlobal` (FTS5), navigates across matching notes, and highlights matches after each note loads.
- [ ] `tests/test_search.cpp` passes headless (`QT_QPA_PLATFORM=offscreen`); build has 0 errors and 0 warnings; all tests pass.
