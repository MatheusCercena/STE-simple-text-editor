# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M1.6a`
- **Title:** Implement `NodeTreeModel` drag-and-drop / inline rename and `MainWindow` sidebar context menu (FR-11), F2 rename, and expand/collapse all (FR-10)

## Allowed Reading (Strict)
- **Docs:** `docs/living/CONVENTIONS.md`, `docs/living/ARCHITECTURE.md` (sections 2, 5.4) *(search `docs/living/SPEC.md` only for `FR-10`, `FR-11` if needed)*
- **Code:** `src/models/NodeTreeModel.h`, `src/models/NodeTreeModel.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`, `src/utils/Types.h`, `tests/CMakeLists.txt`, `tests/test_node_tree_model.cpp`, `tests/test_sidebar_tree.cpp`

## Scope and Deliverables
1. Extend `src/models/NodeTreeModel.h/.cpp`:
   - Enable drag-and-drop (`Qt::MoveAction`) using a custom MIME type (`application/x-ste-node-id`): implement `supportedDropActions`, `mimeTypes`, `mimeData`, `canDropMimeData`, and `dropMimeData`.
   - Enforce cycle protection (`wouldCreateCycle`) inside `canDropMimeData` and `dropMimeData`, rejecting invalid/cyclic drops and emitting `nodeMoveRequested(NodeId sourceId, std::optional<NodeId> targetParentId, int targetRow)` on valid drops.
   - Enable inline rename (`Qt::ItemIsEditable` in `flags` and `setData` for `Qt::EditRole`): trim input, reject empty titles, and emit `nodeRenameRequested(NodeId id, const QString& newTitle)`.
   - Provide tree hierarchy helpers for FR-11 level movement: `canMoveLevelUp(NodeId)`, `canMoveLevelDown(NodeId)`, and target computation (move 1 level up -> sibling of parent; move 1 level down -> child of immediately preceding sibling).
2. Extend `src/ui/MainWindow.h/.cpp`:
   - Configure `sidebarTreeView` for internal drag-and-drop (`setDragEnabled(true)`, `setAcceptDrops(true)`, `setDropIndicatorShown(true)`, `setDragDropMode(QAbstractItemView::InternalMove)`, `setDefaultDropAction(Qt::MoveAction)`).
   - Add right-click context menu on `sidebarTreeView` with all 8 FR-11 actions:
     - Add node (sibling)
     - Add child (subnode)
     - Rename node (also bound to `F2` on `sidebarTreeView`)
     - Duplicate node and its subtrees
     - Move 1 level up (disabled at root)
     - Move 1 level down (disabled when there is no preceding sibling)
     - Delete (move to trash, with simple confirmation)
     - Delete permanently (irreversible deletion, with double confirmation)
   - Add `expandAllNodes()` and `collapseAllNodes()` commands (FR-10) and expose signals for tree mutations (`addSiblingRequested`, `addChildRequested`, `renameNodeRequested`, `duplicateNodeRequested`, `moveNodeRequested`, `moveToTrashRequested`, `deletePermanentlyRequested`) so `M1.6b` wires them to `DatabaseWorker`.
   - Keep confirmation dialogs cleanly testable in headless widget tests (e.g., injectable confirmation callback defaulting to `QMessageBox::question` / double `QMessageBox::warning`).
3. Extend `tests/test_node_tree_model.cpp` and `tests/test_sidebar_tree.cpp`:
   - Test MIME encode/decode, `canDropMimeData` (valid reorder/reparent, root drop, self/descendant cycle rejection), `dropMimeData` signal emission, `setData` rename validation, and `canMoveLevelUp` / `canMoveLevelDown` edge cases.
   - Test `MainWindow` context menu action states (root vs. child vs. first sibling vs. second sibling), `F2` rename trigger, `expandAllNodes()` / `collapseAllNodes()`, and single/double confirmation paths for soft/permanent delete under `QT_QPA_PLATFORM=offscreen`.

## Files Allowed to Create/Edit
- `src/models/NodeTreeModel.h`
- `src/models/NodeTreeModel.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `tests/test_node_tree_model.cpp`
- `tests/test_sidebar_tree.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `NodeTreeModel` supports drag-and-drop with cycle protection, inline rename validation, and level-up/level-down eligibility & target calculation.
- [ ] `MainWindow` provides the full 8-item FR-11 sidebar context menu with accurate enable/disable state, `F2` rename, expand/collapse all (FR-10), and single/double confirmation for soft/permanent delete.
- [ ] All unit and offscreen widget tests pass without hanging on modal dialogs.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
