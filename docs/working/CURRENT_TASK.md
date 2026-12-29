# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M1.6b`
- **Title:** Add async tree/trash mutation slots to `DatabaseWorker`, implement `TrashDialog` (FR-12), and wire `MainWindow` persistence
- **Milestone end:** `v0.1.0-alpha.1`

## Allowed Reading (Strict)
- **Docs:** `docs/living/CONVENTIONS.md`, `docs/living/ARCHITECTURE.md` (sections 2, 3, 5.2, 5.4), `docs/living/DATA_MODEL.md` (section 3.3), `docs/living/adr/0004-trash-retention-infinite-mode.md` *(search `docs/living/SPEC.md` only for `FR-12` if needed)*
- **Code:** `CMakeLists.txt`, `src/utils/Types.h`, `src/persistence/DatabaseRepository.h`, `src/persistence/DatabaseWorker.h`, `src/persistence/DatabaseWorker.cpp`, `src/models/NodeTreeModel.h`, `src/models/NodeTreeModel.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`, `tests/CMakeLists.txt`, `tests/test_database_worker.cpp`, `tests/test_sidebar_tree.cpp`

## Scope and Deliverables
1. Extend `src/persistence/DatabaseWorker.h/.cpp` with async tree and trash mutation slots and signals:
   - Slots: `createNode(std::optional<NodeId> parentId, int sortOrder, const QString& title)`, `renameNode(NodeId id, const QString& newTitle)`, `moveNode(NodeId id, std::optional<NodeId> newParentId, int newOrder)`, `duplicateNode(NodeId id)`, `moveToTrash(NodeId id)`, `fetchTrashNodes()`, `restoreFromTrash(NodeId id)`, `deletePermanently(NodeId id)`, `emptyTrash()`.
   - Signals: `treeNodesUpdated(std::vector<NodeMeta> activeNodes, std::optional<NodeId> focusNodeId)`, `trashNodesLoaded(std::vector<NodeMeta> trashNodes)`, `operationFailed(const QString& operation, const QString& error)`.
   - Ensure all operations execute on the worker thread via `DatabaseRepository`, never block the UI thread, and emit refreshed active/trash node lists after mutations.
   - Update `docs/living/ARCHITECTURE.md` section 5.2 if `DatabaseWorker`'s public contract changes.
2. Implement `src/ui/TrashDialog.h/.cpp` (FR-12) and register it in `CMakeLists.txt`:
   - Pure-black themed modal dialog displaying trashed nodes (`title` + formatted deletion timestamp).
   - Actions: Restore selected node, Delete selected permanently (with confirmation), Empty Trash (with confirmation), and Close; accurate enable/disable states.
   - Signals: `restoreRequested(ste::NodeId id)`, `deletePermanentlyRequested(ste::NodeId id)`, `emptyTrashRequested()`.
   - Injectable confirmation callback (defaulting to `QMessageBox::warning`) so offscreen widget tests never block on modal dialogs.
3. Wire `MainWindow` (`src/ui/MainWindow.h/.cpp`) to `DatabaseWorker` and `TrashDialog`:
   - Add `bindDatabaseWorker(DatabaseWorker* worker)` connecting all sidebar tree mutation signals (`addSiblingRequested`, `addChildRequested`, `renameNodeRequested`, `duplicateNodeRequested`, `moveNodeRequested`, `moveToTrashRequested`, `deletePermanentlyRequested`) to `DatabaseWorker` slots and connecting `treeNodesUpdated` back to `NodeTreeModel::resetFromMetadata` (selecting `focusNodeId` when present).
   - Add `openTrashDialog()` (and a helper/action to launch it) wired to `fetchTrashNodes`, `trashNodesLoaded`, `restoreFromTrash`, `deletePermanently`, and `emptyTrash`.
4. Tests (`tests/CMakeLists.txt`, `tests/test_database_worker.cpp`, `tests/test_trash_dialog.cpp`, `tests/test_sidebar_tree.cpp`):
   - Extend `test_database_worker` to cover all new async tree/trash mutation slots and error handling on a real worker `QThread`.
   - Add `test_trash_dialog` (with `QT_QPA_PLATFORM=offscreen`) testing list population, button states, restore, permanent delete confirmation, and empty trash confirmation.
   - Extend `test_sidebar_tree` to verify end-to-end `MainWindow <-> DatabaseWorker` tree mutation and model refresh round-trips.

## Files Allowed to Create/Edit
- `CMakeLists.txt`
- `src/persistence/DatabaseWorker.h`
- `src/persistence/DatabaseWorker.cpp`
- `src/ui/TrashDialog.h`
- `src/ui/TrashDialog.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `tests/CMakeLists.txt`
- `tests/test_database_worker.cpp`
- `tests/test_trash_dialog.cpp`
- `tests/test_sidebar_tree.cpp`
- `docs/living/ARCHITECTURE.md`

## Acceptance Criteria (Definition of Done)
- [ ] `DatabaseWorker` executes all tree and trash mutations asynchronously on the worker thread and emits updated active/trash node lists.
- [ ] `TrashDialog` displays trashed nodes and supports restore, permanent delete, and empty trash with confirmations and accurate button states.
- [ ] `MainWindow` wires sidebar mutations and `TrashDialog` to `DatabaseWorker`, refreshing `NodeTreeModel` and focusing newly created/duplicated nodes.
- [ ] All unit and offscreen widget tests pass; `debug` and `debug-asan` (if configured) build with 0 errors and 0 warnings and pass all tests.
