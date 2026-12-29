# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M2.5-refactor`
- **Title:** Split `MainToolbar.cpp` by subdomain (`MainToolbar.cpp`, `MainToolbar_Sections.cpp`, `MainToolbar_Icons.cpp`)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/MainToolbar.h`, `src/ui/MainToolbar.cpp`
- **Header only (API contract — do NOT read `.cpp`):** None
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `CMakeLists.txt` (`STE_UI_SOURCES` block)

## Scope and Deliverables
1. Split `src/ui/MainToolbar.cpp` (1055 lines) into three cohesive `.cpp` files sharing `src/ui/MainToolbar.h` (per `CONVENTIONS.md` §2 subdomain `.cpp` split exception) with zero behavior change:
   - `src/ui/MainToolbar_Icons.cpp`: procedural dark-theme `QIcon` and compact button factories (declared as private static helpers in `MainToolbar.h` or shared internal helpers — keep `MainToolbar.h` lean and avoid extra public API).
   - `src/ui/MainToolbar_Sections.cpp`: FR-13 section builders (`buildBasicSection`, `buildTypographySection`, `buildCharacterStyleSection`, `buildParagraphSection`, `buildListSection`, `buildZoomSection`).
   - `src/ui/MainToolbar.cpp`: constructor, stylesheet, hamburger menu, spacer/status/pin setup, accessors, `setPinned`, `setZoomPercent`, `syncFormatState`, `setSaveStatus`, `updatePinButtonVisuals`, `updateColorButtonIcons`.
2. Register `src/ui/MainToolbar_Icons.cpp` and `src/ui/MainToolbar_Sections.cpp` in `STE_UI_SOURCES` in `CMakeLists.txt`.
3. Verify all three files are well within the ~200–450 line target range and all existing tests pass without modification.

## Files Allowed to Create/Edit
- `src/ui/MainToolbar.h`
- `src/ui/MainToolbar.cpp`
- `src/ui/MainToolbar_Icons.cpp`
- `src/ui/MainToolbar_Sections.cpp`
- `CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] `MainToolbar.cpp` is split into `MainToolbar.cpp`, `MainToolbar_Sections.cpp`, and `MainToolbar_Icons.cpp`, each cohesive and under ~450 lines.
- [ ] Public contract and runtime behavior of `MainToolbar` remain completely unchanged.
- [ ] `STE_UI_SOURCES` in `CMakeLists.txt` includes the new `.cpp` files.
- [ ] Build has 0 errors and 0 warnings; all existing tests pass (`17/17`).
