# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M3.3`
- **Title:** Implement viewport-based lazy loading (`QScrollBar::valueChanged`), exact placeholders in `loadResource()`, and `QCache<ImageId, QImage>` (30–50 MB)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/NoteDocument.h`, `src/ui/NoteDocument.cpp`, `src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`, `src/app/SessionController.h`, `src/app/SessionController.cpp`, `src/ui/MainWindow_Session.cpp`, `src/ui/MainWindow_Worker.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/persistence/DatabaseWorker.h`, `src/services/ImagePipeline.h`, `src/ui/MainWindow.h`, `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`NFR-12`, `NFR-18`), `docs/living/ARCHITECTURE.md` (§4.2), `docs/living/DATA_MODEL.md` (§4), `CMakeLists.txt` (`STE_UI_SOURCES`), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **`NoteDocument` (`QCache<ImageId, QImage>` + exact-dimension placeholders):**
   - Replace the manual decoded-image LRU map in `NoteDocument` with `QCache<ImageId, QImage>` using byte cost (`image.sizeInBytes()`) and a configurable hard cap (default 40 MB, clamped/supported in the 30–50 MB range for defaults while allowing smaller caps in tests).
   - Keep `loadResource()` strictly accepting only `db://img/...` (blocking `http://`, `https://`, `file://`, etc., NFR-18).
   - When `db://img/<id>` is requested and not yet decoded in `QCache`, return a lightweight placeholder `QImage` at the exact `width`/`height` recorded in the document's `<img src="db://img/<id>" width="W" height="H">` format (preventing scrollbar jumps) without blocking the UI thread.
   - Support unloading specific distant image IDs (`retainOnlyDecodedImages(const QSet<ImageId>& keepIds)`) and full cache clearing (`clearImageCache()`).
2. **`NoteEditor` viewport-based lazy loading (`src/ui/NoteEditor_Images.cpp` + `NoteEditor.h/.cpp`):**
   - Monitor `verticalScrollBar()->valueChanged` (plus resize/document load) to compute the visible viewport plus a 1-screen vertical margin above and below.
   - Scan image formats (`db://img/<id>`) intersecting that extended viewport, emit a lazy-load request signal for missing images (avoiding duplicate in-flight requests), and unload distant decoded images outside the extended viewport on long notes.
   - When a decoded image arrives, register it in the target `NoteDocument` and trigger layout/viewport repaint without marking the document modified or jumping the scroll position.
3. **Async fetch & decode wiring (`SessionController`, `MainWindow_Worker.cpp`, `MainWindow_Session.cpp`):**
   - Extend `SessionController` to accept lazy image load requests, deduplicate in-flight `ImageId` fetches, emit `requestFetchImageBlob(ImageId)` to `DatabaseWorker::fetchImageBlob`, decode the returned WebP BLOB off the UI thread via `m_imageThreadPool` + `ImagePipeline::decodeWebP`, and emit `imageDecoded(ImageId, QImage)`.
   - Wire `DatabaseWorker::fetchImageBlob` / `imageBlobLoaded` in `MainWindow_Worker.cpp`, wire lazy-load requests/deliveries in `MainWindow_Session.cpp`, and clear the previous document's decoded image cache whenever switching nodes (NFR-12).
4. **Build registration and headless tests:**
   - Register `src/ui/NoteEditor_Images.cpp` in `CMakeLists.txt` (`STE_UI_SOURCES`) if created.
   - Add `tests/test_image_lazy_loading.cpp` (with `QT_QPA_PLATFORM=offscreen` in `tests/CMakeLists.txt`) covering: exact placeholder dimensions and external-scheme blocking in `loadResource()`, `QCache` byte-budget eviction, viewport + 1-screen-margin lazy loading and distant-image unloading on scroll, full image cache clearing on node switch, and end-to-end async WebP fetch/decode without marking the note dirty.

## Files Allowed to Create/Edit
- `src/ui/NoteDocument.h`
- `src/ui/NoteDocument.cpp`
- `src/ui/NoteEditor.h`
- `src/ui/NoteEditor.cpp`
- `src/ui/NoteEditor_Images.cpp`
- `src/app/SessionController.h`
- `src/app/SessionController.cpp`
- `src/ui/MainWindow_Session.cpp`
- `src/ui/MainWindow_Worker.cpp`
- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `tests/test_image_lazy_loading.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `NoteDocument::loadResource()` accepts only `db://img/...` and returns exact-dimension placeholders for unloaded images without scrollbar jumps.
- [ ] `NoteDocument` caches decoded images in `QCache<ImageId, QImage>` bounded by byte cost (default 40 MB) and clears the cache completely when switching nodes.
- [ ] `NoteEditor` monitors `QScrollBar::valueChanged` to load only images inside the viewport + 1 screen margin and unloads distant images outside that range.
- [ ] WebP BLOBs are fetched via `DatabaseWorker::fetchImageBlob` and decoded off the UI thread via `QThreadPool` + `ImagePipeline::decodeWebP`, populating the view without marking the note dirty.
- [ ] `tests/test_image_lazy_loading.cpp` passes headless (`QT_QPA_PLATFORM=offscreen`); build has 0 errors and 0 warnings; all tests pass.
