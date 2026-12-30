# ADR 0007: Standard Selection Highlight Color (`#484848`)

* **Status:** Accepted
* **Date:** 2026-12-30
* **Related requirements:** FR-04

## Context
The application uses a fixed pure-black background (`#000000`) with white foreground text (`#FFFFFF`) across the editor and sidebar (FR-04). The initial selection highlight color (`#222222` / `rgb(34, 34, 34)`) was too close to `#000000`, making selected text in `NoteEditor` and the active/selected node in `SidebarWidget` difficult to distinguish at a glance.

## Decision
Standardize the default UI selection and sidebar hover highlight colors with `#FFFFFF` foreground text as follows:
* **Selection highlight (`#484848` / `rgb(72, 72, 72)`, `QColor(0x48, 0x48, 0x48)`):**
  * Text selection in `NoteEditor` (`QPalette::Highlight` and `selection-background-color`) and toolbar search text inputs.
  * Selected/current node highlight in the sidebar tree (`QTreeView#sidebarTreeView::item:selected`), heading index selection (`QListWidget#headingIndexList::item:selected`), and `MainWindow` / `SidebarWidget` `QPalette::Highlight`.
* **Sidebar item hover highlight (`#242424` / `rgb(36, 36, 36)`):**
  * Pointer hover over items in both the node tree (`QTreeView#sidebarTreeView::item:hover`) and the heading index list (`QListWidget#headingIndexList::item:hover`), with mouse tracking and `Qt::WA_Hover` enabled on both views so hover feedback is immediate and sits at the exact midpoint between `#000000` background and `#484848` selection.

## Rationale
* The previous `#222222` highlight lacked sufficient visual contrast against `#000000`.
* `#484848` makes text selections and the active sidebar node immediately legible while remaining a dark, neutral gray that stays close to the interface's pure-black aesthetic without introducing bright or distracting accent colors.
* `#242424` (`(0 + 72) / 2 = 36`) provides a subtle, symmetric hover state midway between `#000000` and `#484848`, distinguishing hovered items without overpowering the selected item or breaking the pure-black aesthetic.

## Alternatives Considered and Rejected
* **Keeping `#222222` selection / `#141414` hover:** insufficient visibility against `#000000`, especially on lower-brightness displays.
* **Brighter hover tones (e.g. `#959595` or `#6F6F6F`):** introduced too much contrast against the pure-black theme and competed visually with the selected `#484848` item.
* **Using a bright gray or colored accent (e.g. `#666666` or platform blue):** breaks visual cohesion with the minimalist pure-black theme.

## Consequences
* **Positive:** Clear, consistent legibility for both text selection (`#484848`), the active node in the sidebar (`#484848`), and sidebar item hover (`#242424`) while preserving the dark pure-black visual identity.
* **Negative:** Future widgets that define custom selection/hover styling should consistently reference `#484848` (`QColor(0x48, 0x48, 0x48)`) and `#242424` (`QColor(0x24, 0x24, 0x24)`).
