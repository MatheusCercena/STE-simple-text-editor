# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M1.5`
- **Title:** Implement `NodeTreeModel` (`QAbstractItemModel`, lazy metadata loading, cycle protection) and sidebar `QTreeView` in `MainWindow`

## Allowed Reading (Strict)
- **Docs:** `docs/living/CONVENTIONS.md`, `docs/living/ARCHITECTURE.md` (sections 2, 5.4) *(search `docs/living/SPEC.md` only for `FR-04`, `FR-08`, `FR-09`, `FR-10` if needed)*
- **Code:** `CMakeLists.txt`, `src/models/NodeTreeModel.h`, `src/ui/MainWindow.h`, `src/main.cpp`, `src/utils/Types.h`, `tests/CMakeLists.txt`

## Scope and Deliverables
1. Implement `src/models/NodeTreeModel.cpp` (and add required `QAbstractItemModel` overrides and private data structures in `src/models/NodeTreeModel.h`, preserving the public contract in `ARCHITECTURE.md` section 5.4):
   - Full `QAbstractItemModel` implementation (`index`, `parent`, `rowCount`, `columnCount`, `data`, `flags`) backed strictly by lightweight `NodeMeta` records (no HTML/BLOB content in memory).
   - `resetFromMetadata(std::vector<NodeMeta> nodes)`: rebuilds the tree deterministically sorted by `sortOrder` (with `id` tie-breaker), ignoring deleted nodes (`isDeleted == true`) and safely attaching any orphan node (missing parent) to root.
   - `nodeIdForIndex(const QModelIndex& index)`, `indexForNodeId(NodeId id)`, and `wouldCreateCycle(NodeId sourceId, std::optional<NodeId> targetParentId)` (detects self-parenting and descendant cycles).
   - Emit `beginResetModel()` / `endResetModel()` cleanly and maintain an `O(1)` lookup map (`NodeId` -> internal node pointer) so `indexForNodeId` and `wouldCreateCycle` scale cleanly to 10,000+ nodes.
2. Implement `src/ui/MainWindow.cpp` (updating `src/ui/MainWindow.h` and `src/main.cpp` as needed):
   - Pure-black (`#000000`) main window containing a horizontal `QSplitter` with a left sidebar `QTreeView` bound to `NodeTreeModel` (header hidden, single selection, dark styling) and a dark placeholder right pane (for `NoteEditor` in M2).
   - Update `src/main.cpp` to instantiate `ste::MainWindow` instead of an inline placeholder `QMainWindow`.
3. Add `src/models/NodeTreeModel.h/.cpp` and `src/ui/MainWindow.h/.cpp` to `STE_CORE_SOURCES` in `CMakeLists.txt`.
4. Add unit and widget tests registered in `tests/CMakeLists.txt`:
   - `tests/test_node_tree_model.cpp` (`QTEST_GUILESS_MAIN`): tests empty model, multi-level hierarchy, `sortOrder` ordering, orphan fallback to root, deleted node filtering, `nodeIdForIndex`/`indexForNodeId` round-trips, `wouldCreateCycle` (self, direct child, deep descendant, valid sibling/root), and `QAbstractItemModelTester` (if available) or structural invariants.
   - `tests/test_sidebar_tree.cpp` (`QT_QPA_PLATFORM=offscreen` in CTest `ENVIRONMENT`): verifies `MainWindow` mounts the `QTreeView` bound to `NodeTreeModel` and displays populated hierarchy cleanly.

## Files Allowed to Create/Edit
- `src/models/NodeTreeModel.h`
- `src/models/NodeTreeModel.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `src/main.cpp`
- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `tests/test_node_tree_model.cpp`
- `tests/test_sidebar_tree.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `NodeTreeModel` accurately models multi-level hierarchies from `NodeMeta` only, resolves `NodeId` <-> `QModelIndex` cleanly, and rejects self/descendant cycles via `wouldCreateCycle`.
- [ ] `MainWindow` displays the pure-black (`#000000`) sidebar `QTreeView` bound to `NodeTreeModel` inside a splitter, and `src/main.cpp` launches `ste::MainWindow`.
- [ ] `test_node_tree_model` runs headless (`QTEST_GUILESS_MAIN`) and `test_sidebar_tree` runs with `QT_QPA_PLATFORM=offscreen`.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
