# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M1.7`
- **Title:** Preserve sidebar tree expansion state across mutations and disable UI animations globally

## Allowed Reading (Strict)
- **Docs:** `docs/living/CONVENTIONS.md`, `docs/living/ARCHITECTURE.md` (sections 1, 5.4), `docs/living/adr/0005-disable-ui-animations.md` *(search `docs/living/SPEC.md` only for `FR-10`, `FR-11`, `NFR-04` if needed)*
- **Code:** `src/main.cpp`, `src/models/NodeTreeModel.h`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`, `tests/test_sidebar_tree.cpp`

## Scope and Deliverables
1. Preserve sidebar tree expansion state in `MainWindow` (`src/ui/MainWindow.h/.cpp`) across all tree mutations and context-menu actions (FR-10, FR-11):
   - Before calling `m_nodeTreeModel->resetFromMetadata(...)` in `applyTreeNodesUpdate`, snapshot the `NodeId` of every currently expanded node in `m_sidebarTreeView`.
   - After resetting the model, restore the expanded state for every snapshotted `NodeId` that still exists in `m_nodeTreeModel` (without collapsing unaffected branches).
   - When `focusNodeId` is present, continue expanding its ancestors, setting it as the current index, and scrolling to it while keeping all previously expanded unaffected branches open.
2. Disable UI animations globally (NFR-04, ADR 0005):
   - In `src/main.cpp`, disable all Qt UI transition effects at application bootstrap via `QApplication::setEffectEnabled(..., false)` (`Qt::UI_AnimateMenu`, `Qt::UI_FadeMenu`, `Qt::UI_AnimateCombo`, `Qt::UI_AnimateTooltip`, `Qt::UI_FadeTooltip`, `Qt::UI_AnimateToolBox`).
   - In `MainWindow` (`src/ui/MainWindow.cpp`), explicitly call `setAnimated(false)` on `MainWindow` and `m_sidebarTreeView->setAnimated(false)`.
3. Offscreen widget tests (`tests/test_sidebar_tree.cpp`):
   - Verify `MainWindow::isAnimated()` is `false` and `sidebarTreeView()->isAnimated()` is `false`.
   - Verify that expanded branches (including sibling branches above/below the mutated node, e.g., an expanded `Specs` branch when adding a sibling to `Meeting Notes`) stay expanded across add sibling, add child, rename, duplicate, move, move-to-trash, and restore operations.

## Files Allowed to Create/Edit
- `src/main.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `tests/test_sidebar_tree.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] All sidebar tree mutations and context-menu actions preserve the expansion state of all unaffected expanded nodes (no automatic collapsing).
- [ ] `MainWindow` and `sidebarTreeView` have animations disabled (`isAnimated() == false`), and `src/main.cpp` disables Qt global UI effects at startup.
- [ ] Offscreen tests in `test_sidebar_tree` cover expansion preservation across tree mutations and disabled animation flags.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
