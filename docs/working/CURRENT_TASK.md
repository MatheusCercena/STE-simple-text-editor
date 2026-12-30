# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M3.4b`
- **Title:** Implement modal crop/aspect-ratio dialog (`QPainter`) and zoom viewer window (FR-22, NFR-14), wire them into `NoteEditor` and `MainWindow`, and create milestone tag `v0.3.0-alpha.1`
- **Milestone end:** `v0.3.0-alpha.1`

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/MainWindow.h`, `src/ui/MainWindow_Session.cpp`, `src/ui/MainWindow_Worker.cpp`, `src/ui/NoteEditor.h`, `src/ui/NoteEditor_Images.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/ui/NoteDocument.h`, `src/services/ImagePipeline.h`, `src/persistence/DatabaseWorker.h`, `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-22`, `NFR-14`), `CMakeLists.txt` (`STE_UI_SOURCES`), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **Modal Crop & Aspect-Ratio Dialog (`src/ui/ImageCropDialog.h`, `src/ui/ImageCropDialog.cpp`):**
   - Pure Qt Widgets + `QPainter` modal dialog (pure-black/dark consistent theme, zero animations per ADR 0005) taking a source `QImage`.
   - Renders the image scaled-to-fit inside a crop canvas with a darkened exterior mask, crisp crop rectangle, and draggable corner/edge handles + draggable interior selection.
   - Provides aspect-ratio selector presets (`Free`, `Original`, `1:1`, `4:3`, `16:9`) that constrain the crop rectangle immediately and during drag, plus a Reset button and Apply/Cancel buttons.
   - Exposes `cropRect() const` (in source image pixel coordinates) and `croppedImage() const` (returning the cropped `QImage`, clamped to valid source bounds with a minimum size of 16x16 px).
2. **Zoom Viewer Window (`src/ui/ImageZoomDialog.h`, `src/ui/ImageZoomDialog.cpp`):**
   - Separate window (`QDialog` with window flags allowing maximize/resize, pure-black canvas, zero animations) displaying the stored WebP `QImage` (NFR-14).
   - Supports Zoom In (`+` / Ctrl++), Zoom Out (`-` / Ctrl+-), Fit to Window, Actual Size (`100%`), Ctrl+MouseWheel zoom, and scrollable viewing via `QScrollArea`, with a discreet zoom percentage readout.
3. **Wiring in `NoteEditor` & `MainWindow` (`NoteEditor.h`, `NoteEditor_Images.cpp`, `MainWindow.h`, `MainWindow_Session.cpp`, `MainWindow_Worker.cpp`, `CMakeLists.txt`):**
   - Add `NoteEditor::replaceInlineImage(int docPosition, const QImage& image)` to replace the inline image at `docPosition` with a pending `db://img/pending_<token>` image inside a single Undo/Redo edit block and emit `imageInsertRequested(tempToken, normalizedImage)`.
   - Connect `NoteEditor::imageZoomRequested(int docPosition, ste::ImageId id)` and `NoteEditor::imageEditRequested(int docPosition, ste::ImageId id)` in `MainWindow`:
     - Resolve the decoded `QImage` from `NoteDocument` cache if available, or fetch the WebP BLOB asynchronously via `DatabaseWorker::loadImage` + `ImagePipeline::decodeWebp` (keeping UI thread non-blocking).
     - On zoom request: open `ImageZoomDialog` with the decoded WebP `QImage`.
     - On edit/crop request: open modal `ImageCropDialog`, and if accepted, call `NoteEditor::replaceInlineImage(docPosition, croppedImage)` so the cropped image is encoded to WebP asynchronously, deduplicated/stored in SQLCipher, and updated cleanly in the document with Undo support.
4. **Headless tests (`tests/test_image_dialogs.cpp`, `tests/CMakeLists.txt`):**
   - Register `test_image_dialogs` with `QT_QPA_PLATFORM=offscreen`.
   - Test `ImageCropDialog`: default full-image crop, aspect-ratio preset clamping (`1:1`, `16:9`), programmatic/mouse crop adjustment, `croppedImage()` dimensions/pixels, and Reset.
   - Test `ImageZoomDialog`: initial display, zoom in/out/100%/fit state transitions and clamping.
   - Test `NoteEditor::replaceInlineImage()`: replaces image at `docPosition`, emits `imageInsertRequested`, resolves pending ID, and single-step Undo restores the original image format.

## Files Allowed to Create/Edit
- `src/ui/ImageCropDialog.h`
- `src/ui/ImageCropDialog.cpp`
- `src/ui/ImageZoomDialog.h`
- `src/ui/ImageZoomDialog.cpp`
- `src/ui/NoteEditor.h`
- `src/ui/NoteEditor_Images.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow_Session.cpp`
- `src/ui/MainWindow_Worker.cpp`
- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `tests/test_image_dialogs.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `ImageCropDialog` renders the image with `QPainter`, enforces aspect-ratio presets and minimum crop bounds, and returns the accurately cropped `QImage` without animations.
- [ ] `ImageZoomDialog` opens the stored WebP `QImage` in a separate scrollable window with zoom in/out/fit/100% controls.
- [ ] `NoteEditor::imageEditRequested` and `NoteEditor::imageZoomRequested` are wired in `MainWindow` (using cached image or async `DatabaseWorker` fetch + `ImagePipeline::decodeWebp`), and applying a crop replaces the inline image with single-step Undo support and async WebP persistence.
- [ ] `tests/test_image_dialogs.cpp` passes headless (`QT_QPA_PLATFORM=offscreen`); `debug` and `debug-asan` presets build with 0 errors and 0 warnings and all tests pass.
