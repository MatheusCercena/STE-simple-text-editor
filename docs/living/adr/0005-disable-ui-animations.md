# ADR 0005: Globally Disable UI Animations

* **Status:** Accepted
* **Date:** 2026-12-29
* **Related requirements:** NFR-04

## Context
Qt 6 Widgets enables visual transition effects by default on several desktop environments (such as fade/slide animations on menus, tooltips, combo boxes, toolboxes, and animated expand/collapse transitions in views like `QTreeView`). Even short cosmetic animations add perceived input latency, trigger extra repaint frames on the CPU raster engine, and conflict with the editor's core goal of extreme lightness and instantaneous responsiveness.

## Decision
Disable UI transition animations **globally** across the entire Qt 6 Widgets interface as a permanent application standard:
* At application bootstrap (`src/main.cpp`), disable all Qt UI effects via `QApplication::setEffectEnabled(..., false)` (`UI_AnimateMenu`, `UI_FadeMenu`, `UI_AnimateCombo`, `UI_AnimateTooltip`, `UI_FadeTooltip`, `UI_AnimateToolBox`).
* Explicitly enforce `setAnimated(false)` on `QMainWindow` and item views (such as `QTreeView`).
* Do not introduce `QPropertyAnimation` or cosmetic transition effects in any widget or dialog.

## Alternatives Considered and Rejected
* **Keeping default Qt platform animations:** introduces unnecessary visual lag and extra CPU repaint cycles during frequent actions (opening context menus, expanding/collapsing branches, showing tooltips).
* **Adding a user-configurable "Enable animations" toggle in Settings:** violates the strict minimalist Settings scope (FR-03) and adds maintenance surface for a feature that contradicts NFR-04.

## Consequences
* **Positive:** Instant visual feedback across tree navigation, menus, tooltips, and dialogs; fewer redundant raster repaints; consistent ultra-responsive feel across Arch Linux desktop environments and window managers.
* **Negative:** No smooth easing/fading transitions; every new view or window widget added in future milestones must follow the `setAnimated(false)` convention.
