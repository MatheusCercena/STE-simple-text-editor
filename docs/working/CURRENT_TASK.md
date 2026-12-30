# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M3.4a`
- **Title:** Implement interactive handle-based image resizing in `NoteEditor` (selection outline, drag handles, aspect-ratio preservation, undoable resize, context-menu hooks for edit/zoom, FR-22)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`, `src/ui/NoteEditor_Images.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/ui/NoteDocument.h`, `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-22`, `NFR-14`), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **Inline image hit-testing & selection state in `NoteEditor` (`NoteEditor_Images.cpp`, `NoteEditor.h`, `NoteEditor.cpp`):**
   - Detect clicks on inline `QTextImageFormat` fragments in `mousePressEvent()`, compute the image's viewport bounding rect, and track the selected image's document position/format.
   - Draw a crisp, non-animated selection border and 4 corner (and/or edge) resize handles in `paintEvent()` over the selected image (respecting ADR 0005: zero animations).
   - Clear image selection when clicking outside the image, moving the cursor away, or switching documents.
2. **Interactive handle-based resizing (`mousePressEvent`, `mouseMoveEvent`, `mouseReleaseEvent`):**
   - Hit-test resize handles on press and update cursor shape (`Qt::SizeFDiagCursor` / `Qt::SizeBDiagCursor`) on hover/drag.
   - While dragging a handle, show a live resized preview rectangle/dimensions and enforce a sensible minimum size (e.g., 32 px) and aspect-ratio preservation by default (maintaining clean integer `width`/`height`).
   - On mouse release, commit the updated `width`/`height` into the fragment's `QTextImageFormat` inside a single Undo/Redo edit block so Ctrl+Z cleanly reverts the resize and marks the document dirty.
3. **Context-menu & double-click hooks for `M3.4b`:**
   - When right-clicking on an inline image, include image-specific actions (`Edit / Crop Image...`, `View Image (Zoom)...`) in `createEditorContextMenu()` that emit dedicated signals (`imageEditRequested(int docPosition, ste::ImageId id)` and `imageZoomRequested(int docPosition, ste::ImageId id)`).
   - Also emit `imageZoomRequested(...)` on double-clicking an inline image so `M3.4b` can wire the modal crop dialog and zoom viewer directly without reworking hit-testing.
4. **Headless tests:**
   - Add `tests/test_image_resize.cpp` (registered with `QT_QPA_PLATFORM=offscreen` in `tests/CMakeLists.txt`) covering: clicking an inline image selects it, clicking outside clears selection, dragging a corner handle resizes `QTextImageFormat` width/height preserving aspect ratio and respecting minimum size, Ctrl+Z undo restores previous dimensions, and context menu / double-click emits the edit/zoom hooks.

## Files Allowed to Create/Edit
- `src/ui/NoteEditor.h`
- `src/ui/NoteEditor.cpp`
- `src/ui/NoteEditor_Images.cpp`
- `tests/CMakeLists.txt`
- `tests/test_image_resize.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] Clicking an inline image selects it and renders non-animated selection outline + resize handles in `paintEvent()`.
- [ ] Dragging a resize handle updates the inline image's `QTextImageFormat` `width`/`height` with aspect-ratio preservation, minimum-size clamping, and single-step Undo/Redo support.
- [ ] Right-clicking an inline image exposes `Edit / Crop Image...` and `View Image (Zoom)...` actions, and double-clicking emits the zoom request signal.
- [ ] `tests/test_image_resize.cpp` passes headless (`QT_QPA_PLATFORM=offscreen`); build has 0 errors and 0 warnings; all tests pass.
