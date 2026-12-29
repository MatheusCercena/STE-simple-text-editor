# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M3.2-refactor`
- **Title:** Split `NoteEditor.cpp` (925 lines) by subdomain (`NoteEditor.cpp`, `NoteEditor_Formatting.cpp`, `NoteEditor_Zoom.cpp`) with zero behavior change

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/ui/NoteDocument.h`, `src/utils/FontRegistry.h`, `src/utils/HtmlSanitizer.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `CMakeLists.txt` (`STE_UI_SOURCES`)

## Scope and Deliverables
1. Split `src/ui/NoteEditor.cpp` (currently 925 lines) into cohesive subdomain translation units sharing the existing `src/ui/NoteEditor.h` public contract (zero behavior change, zero public API changes):
   - `src/ui/NoteEditor.cpp`: constructor, document lifecycle (`noteDocument`, `setActiveNoteDocument`), paste/rich-paste settings (`setPromptForRichPasteEnabled`, `promptForRichPasteEnabled`, `setRichPasteConfirmCallback`, `insertFromMimeData`), navigation/events (`jumpToBlock`, `triggerVisibleImagesLoad`, `mouse*Event`, `paintEvent`, `contextMenuEvent`), and `emitFormatStateChanged`.
   - `src/ui/NoteEditor_Formatting.cpp`: typography and formatting methods (`setCuratedFontCategory`, `applyFontCategory`, `applyFontPointSize`, `applyHeadingLevel`, `toggleBold`, `toggleItalic`, `toggleUnderline`, `setTextColorValue`, `setHighlightColorValue`, `toggleSelectionCase`, `setParagraphAlignment`, `increaseIndent`, `decreaseIndent`, `setListStyle`, `toggleListStyle`, `currentFormatState`, `applyCharFormat`, `logicalPointSizeForFormat`, `fontCategoryForFormat`).
   - `src/ui/NoteEditor_Zoom.cpp`: logical HTML serialization and zoom scaling (`loadLogicalHtml`, `toLogicalHtml`, `zoomPercent`, `setZoomPercent`, `zoomInStep`, `zoomOutStep`, `resetZoom`, `applyScaledFont`, `rescaleDocumentFontSizes`).
   - Optional internal header `src/ui/NoteEditor_Internal.h` (private to `src/ui/`) if helper functions/constants are shared across the split `.cpp` files.
2. Register the new `.cpp` (and optional `_Internal.h`) files under `STE_UI_SOURCES` in `CMakeLists.txt`.
3. Verify all existing tests pass without modification (`test_note_editor`, `test_toolbar_formatting`, `test_heading_index`, `test_special_char_picker`, and full `ctest` suite).

## Files Allowed to Create/Edit
- `src/ui/NoteEditor.cpp`
- `src/ui/NoteEditor_Formatting.cpp`
- `src/ui/NoteEditor_Zoom.cpp`
- `src/ui/NoteEditor_Internal.h` (optional, only if shared internal helpers are needed)
- `CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] `src/ui/NoteEditor.h` public API is unchanged and behavior is 100% preserved.
- [ ] Each split `.cpp` file (`NoteEditor.cpp`, `NoteEditor_Formatting.cpp`, `NoteEditor_Zoom.cpp`) sits within the `CONVENTIONS.md` §2.1 target range (~200–450 lines).
- [ ] Build has 0 errors and 0 warnings; all tests pass (`ctest --preset debug --output-on-failure`).
