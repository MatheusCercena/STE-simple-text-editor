# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M3.3-refactor`
- **Title:** Split `MainWindow.cpp` (814 lines) by subdomain (`MainWindow.cpp`, `MainWindow_Worker.cpp`, `MainWindow_Session.cpp`) per `CONVENTIONS.md` §2.1

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/app/SessionController.h`, `src/models/NodeTreeModel.h`, `src/persistence/DatabaseWorker.h`, `src/ui/MainToolbar.h`, `src/ui/NoteDocument.h`, `src/ui/NoteEditor.h`, `src/ui/SidebarWidget.h`, `src/ui/TrashDialog.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `CMakeLists.txt` (`STE_UI_SOURCES` block)

## Scope and Deliverables
1. **Subdomain split of `MainWindow.cpp` with zero behavior change:**
   - Keep `src/ui/MainWindow.h` public API intact (no behavioral or signature changes).
   - `src/ui/MainWindow.cpp`: construction/destruction, theme/layout setup, accessors, toolbar pin/reveal geometry, window events (`changeEvent`, `closeEvent`, `resizeEvent`, `showEvent`), `wireToolbarToEditor()`, and color picker helper.
   - `src/ui/MainWindow_Worker.cpp`: `bindDatabaseWorker()`, `openTrashDialog()`, `expandAllNodes()`, `collapseAllNodes()`, `setConfirmationCallback()`, `createSidebarContextMenu()`, and `handleWorkerOperationFailed()`.
   - `src/ui/MainWindow_Session.cpp`: `wireSessionController()`, `applyNoteContent()`, `clearEditorContent()`, `clearCachedDocuments()`, `removeCachedDocument()`, and `handleNodeInvalidated()`.
2. **Build registration (`CMakeLists.txt`):**
   - Register `src/ui/MainWindow_Worker.cpp` and `src/ui/MainWindow_Session.cpp` in `STE_UI_SOURCES`.
3. **Verification:**
   - Ensure each resulting `.cpp` file stays comfortably within the `CONVENTIONS.md` §2.1 target range (~200–450 lines), with 0 warnings, 0 errors, and all 21 existing tests passing unchanged.

## Files Allowed to Create/Edit
- `src/ui/MainWindow.cpp`
- `src/ui/MainWindow_Worker.cpp`
- `src/ui/MainWindow_Session.cpp`
- `CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] `MainWindow.cpp` is split into `MainWindow.cpp`, `MainWindow_Worker.cpp`, and `MainWindow_Session.cpp` with each file <= 450 lines and zero behavior change.
- [ ] `CMakeLists.txt` registers the new `.cpp` files under `STE_UI_SOURCES`.
- [ ] Build has 0 errors and 0 warnings; all 21 tests pass (`ctest --preset debug --output-on-failure`).
