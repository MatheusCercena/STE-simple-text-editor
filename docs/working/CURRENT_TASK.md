# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M2.4-refactor`
- **Title:** Extract `SidebarWidget` (`src/ui/`) from `MainWindow` and segment `CMakeLists.txt` source lists by layer

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/models/NodeTreeModel.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `CMakeLists.txt` (`ste_core` source list block), `docs/living/ARCHITECTURE.md` (Section 2 `Directory Mapping` & `Responsibility Extraction Rule`)

## Scope and Deliverables
1. Create `SidebarWidget` (`src/ui/SidebarWidget.h/.cpp`) owning the left sidebar vertical `QSplitter`, `NodeTreeModel`, `QTreeView`, hidden-by-default `headingIndexContainer`, `F2` rename shortcut, sidebar context menu creation (FR-11), `expandAll`/`collapseAll` (FR-10), expansion-state preservation across `applyTreeNodesUpdate()`, and confirmation callback hook.
2. Refactor `MainWindow` (`src/ui/MainWindow.h/.cpp`) to embed `SidebarWidget` and keep all existing public getters/slots/signals intact via thin delegation so existing tests (`test_main_layout`, `test_sidebar_tree`, `test_toolbar_formatting`) pass unchanged.
3. Keep pure-black `#000000` theme contrast (FR-04) and zero UI animations (`setAnimated(false)`, ADR 0005).
4. Segment the `ste_core` source list in `CMakeLists.txt` by architectural layer (`STE_APP_SOURCES`, `STE_UI_SOURCES`, `STE_MODEL_SOURCES`, `STE_SERVICE_SOURCES`, `STE_PERSISTENCE_SOURCES`, `STE_UTIL_SOURCES`) per `CONVENTIONS.md` §2.1, registering `src/ui/SidebarWidget.h` and `src/ui/SidebarWidget.cpp` in `STE_UI_SOURCES`.
5. No behavior change: all existing tests must pass cleanly without weakening or modifying assertions.

## Files Allowed to Create/Edit
- `src/ui/SidebarWidget.h`
- `src/ui/SidebarWidget.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] `SidebarWidget` encapsulates sidebar tree, context menu, F2 rename, expansion preservation, and heading container with clean signals/slots.
- [ ] `MainWindow.cpp` drops well below 500 lines while keeping existing public contracts and behavior identical.
- [ ] `CMakeLists.txt` organizes `ste_core` sources into the 6 layer variables defined in `CONVENTIONS.md` §2.1.
- [ ] Build has 0 errors and 0 warnings; all 14 existing tests pass unchanged.
