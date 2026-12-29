# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M2.3b`
- **Title:** Wire essential formatting actions on `MainToolbar` and `NoteEditor` (FR-13: basic actions, typography, character style, paragraph, lists, zoom)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/MainToolbar.h`, `src/ui/MainToolbar.cpp`, `src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/FontRegistry.h`, `src/ui/NoteDocument.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-01`, `FR-02`, `FR-13`, `FR-14`), `tests/CMakeLists.txt` (test target registration block)

## Scope and Deliverables
1. Extend `NoteEditor` (`src/ui/NoteEditor.h/.cpp`) with FR-13 formatting APIs:
   - Character style: toggle bold, italic, underline, set text color, set highlight/background color, toggle uppercase/lowercase on selection.
   - Typography: apply curated font family (`FontCategory`), apply point size (preserving zoom scaling cleanly), apply heading style (Normal, H1, H2, H3 via block `headingLevel` so future `HeadingIndex` FR-17 picks it up cleanly).
   - Paragraph: alignment (`left`, `center`, `right`, `justify`), increase/decrease paragraph indent.
   - Lists: toggle/switch list style (`None`, bullets `ListDisc`, arrows via custom/unicode marker or supported Qt list style, numbered `ListDecimal`).
   - Query helper returning current cursor formatting state (for syncing toolbar controls without blocking or triggering feedback loops).
2. Extend `MainToolbar` (`src/ui/MainToolbar.h/.cpp`) with grouped, always-visible (unless resized) FR-13 sections alongside the existing hamburger menu and pin button:
   - Basic actions: Cut, Copy, Paste, Undo (`Ctrl+Z`), Redo (`Ctrl+Y`).
   - Typography: curated font selector (`FontRegistry::primaryFamilyNames()`, 3 Noto fonts per ADR 0006), font size selector, heading style selector (Normal, H1, H2, H3).
   - Character style: Bold, Italic, Underline, Text Color, Highlight/Background Color, Toggle Case (`Aa`).
   - Paragraph: Align Left, Center, Right, Justify, Increase Indent, Decrease Indent.
   - Lists: List button with dropdown menu to switch between bullet, arrow, and numbered list styles.
   - Text zoom: zoom out (`-`), zoom readout (`100%`), zoom in (`+`), reset (`50%`–`200%`, `10%` step per ADR 0006).
   - Keep zero UI animations (ADR 0005) and `#000000` dark-theme contrast (FR-04).
3. Wire `MainToolbar` signals to `NoteEditor` actions/slots in `MainWindow` (`src/ui/MainWindow.h/.cpp`), syncing active selection/cursor state back to toolbar controls and `zoomPercentChanged`.
4. Add offscreen widget tests in `tests/test_toolbar_formatting.cpp` (`QT_QPA_PLATFORM=offscreen`) covering:
   - All 6 FR-13 toolbar groups exist and emit/execute their actions (basic, typography, character style, paragraph, lists dropdown, zoom).
   - Bold/italic/underline, uppercase/lowercase toggle, heading level (H1–H3), alignment, indent increase/decrease, list switching (bullets, arrows, numbered), and zoom controls update `NoteEditor` state accurately.
   - Curated font selector contains strictly the 3 ADR 0006 Noto categories.
   - Undo/Redo toolbar actions remain scoped to the active `NoteDocument`.

## Files Allowed to Create/Edit
- `src/ui/MainToolbar.h`
- `src/ui/MainToolbar.cpp`
- `src/ui/NoteEditor.h`
- `src/ui/NoteEditor.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `tests/CMakeLists.txt`
- `tests/test_toolbar_formatting.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] All 6 FR-13 toolbar sections are present, grouped, dark-themed, and wired to `NoteEditor`.
- [ ] Typography selector exposes strictly the 3 curated Noto font categories (ADR 0006) and zoom operates in `50%`–`200%` with `10%` steps.
- [ ] Heading styles set `QTextBlockFormat::setHeadingLevel()` (`0` for Normal, `1`–`3` for H1–H3) ready for `HeadingIndex` (FR-17).
- [ ] All formatting operations participate in document-scoped Undo/Redo without mutating the sidebar tree.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
