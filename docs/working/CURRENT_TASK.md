# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M2.1`
- **Title:** Implement 3-element layout (FR-08), responsive splitter (FR-06), `#000000` theme (FR-04), and single toolbar with hamburger menu and pin button (FR-01, FR-02, FR-05)

## Allowed Reading (Strict)
- **Docs:** `docs/living/CONVENTIONS.md`, `docs/living/ARCHITECTURE.md` (sections 2, 5.4) *(search `docs/living/SPEC.md` only for `FR-01`, `FR-02`, `FR-04`, `FR-05`, `FR-06`, `FR-08` if needed)*
- **Code:** `CMakeLists.txt`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`, `tests/CMakeLists.txt`, `tests/test_sidebar_tree.cpp`

## Scope and Deliverables
1. Implement `src/ui/MainToolbar.h/.cpp` and register it in `CMakeLists.txt`:
   - Full-width single `QToolBar` (non-movable, non-floatable, pure-black `#000000` theme, native overflow handling in narrow windows per FR-06).
   - First button on the left: hamburger menu (`QToolButton` with `QMenu`) containing the FR-02 global actions: New File, Open File, Save File, Save As, Export Page to PDF, Export Database (.db), Trash, and Settings (each exposing an explicit `objectName` and emitting a dedicated signal; Trash wired to `MainWindow::openTrashDialog`).
   - Pin/unpin toggle button (FR-05) that emits `pinToggled(bool pinned)` so `MainWindow` hides or shows the toolbar.
   - Public helper accessors for its menu, actions, and pin button to allow direct offscreen testing.
2. Update `src/ui/MainWindow.h/.cpp` for the 3-element layout (FR-01, FR-04, FR-05, FR-06, FR-08):
   - Remove the temporary `QMenuBar` (`Tools -> Open Trash...`) introduced in `M1.6b` so no traditional menu bar exists (FR-01, FR-08).
   - Mount `MainToolbar` at the top spanning full width, plus a discreet corner reveal button (visible only when the toolbar is unpinned/hidden, FR-05) to restore the toolbar.
   - Ensure the left sidebar uses a vertical container/splitter holding `sidebarTreeView` in the upper area and a hidden-by-default lower heading container reserved for `HeadingIndex` (FR-08), keeping the responsive horizontal splitter between sidebar and editor area (FR-06).
   - Update `openTrashAction()` to point to the Trash action inside the `MainToolbar` hamburger menu so existing callers and tests stay compatible.
   - Preserve pure-black `#000000` styling across toolbar, menus, splitters, sidebar, and editor placeholder (FR-04).
3. Tests (`tests/CMakeLists.txt`, `tests/test_main_layout.cpp`, and update `tests/test_sidebar_tree.cpp` if needed):
   - Add `test_main_layout` (with `QT_QPA_PLATFORM=offscreen`) verifying:
     - No visible `QMenuBar` (FR-01/FR-08).
     - Single pure-black `MainToolbar` with hamburger menu containing all 8 FR-02 actions in order and emitting their signals.
     - Pin/unpin hides the toolbar and shows the discreet corner reveal button; clicking the reveal button restores the toolbar (FR-05).
     - Responsive resizing down to a narrow width keeps the layout intact without breaking splitter/toolbar state (FR-06).
     - Clicking Trash in the hamburger menu opens `TrashDialog` (preserving `M1.6b` integration).

## Files Allowed to Create/Edit
- `CMakeLists.txt`
- `src/ui/MainToolbar.h`
- `src/ui/MainToolbar.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `tests/CMakeLists.txt`
- `tests/test_main_layout.cpp`
- `tests/test_sidebar_tree.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `MainWindow` has no traditional top menu bar and uses the 3-element `#000000` layout (top toolbar, left sidebar with tree + reserved heading area, main editor area).
- [ ] `MainToolbar` provides the left-aligned hamburger menu with all 8 FR-02 global actions and working Trash action integration.
- [ ] Pin/unpin button hides `MainToolbar` and reveals a discreet corner button that restores it.
- [ ] Layout resizes cleanly with adjustable splitter and toolbar overflow enabled for narrow windows.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
