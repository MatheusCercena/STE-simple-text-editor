# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M3.2`
- **Title:** Implement asynchronous image insertion (`QtConcurrent::run` + SHA-256 + deduplication NFR-13) via Ctrl+V, Drag-and-Drop, and context menu

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`, `src/ui/NoteDocument.h`, `src/ui/NoteDocument.cpp`, `src/app/SessionController.h`, `src/app/SessionController.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/services/ImagePipeline.h`, `src/persistence/DatabaseWorker.h`, `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-21`, `NFR-11`, `NFR-13`), `docs/living/ARCHITECTURE.md` (`4.2 Asynchronous Image Insertion`), `docs/living/DATA_MODEL.md` (`3.2 Deduplication`), `CMakeLists.txt` (`Qt6::Concurrent`), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **`NoteDocument` (`src/ui/NoteDocument.h`, `src/ui/NoteDocument.cpp`):**
   - Support pending RAM images under `db://img/pending_<token>` in `loadResource()`, plus `takePendingImage(int tempToken)` / `resolvePendingImage(int tempToken, ImageId finalId)` to promote a pending image into the decoded cache without re-decoding.
   - Add a static `extractImageIds(const QString& html)` helper returning unique/ordered `ImageId` values from `<img src="db://img/<id>">` tags (ignoring `pending_*` tokens) for `node_image_refs` sync.
2. **`NoteEditor` (`src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`):**
   - Support inline image insertion via:
     - **Ctrl+V paste** (`insertFromMimeData` when `source->hasImage()` or local image file URLs),
     - **Drag-and-Drop** (`canInsertFromMimeData` + `insertFromMimeData` for `QImage` and local image file URLs),
     - **Context menu** (`contextMenuEvent` with an "Insert Image..." action backed by an injectable file-picker callback for headless testing, defaulting to `QFileDialog::getOpenFileName`).
   - Implement `insertInlineImage(const QImage& image)`: generates a monotonic `tempToken`, computes display `width`/`height` capped to 1280 px without upscaling (matching `ImagePipeline` downscale dimensions), registers the pending `QImage` in `NoteDocument`, inserts `<img src="db://img/pending_<token>" width="W" height="H">`, and emits `imageInsertRequested(int tempToken, const QImage& image)`.
   - Implement `resolvePendingImage(int tempToken, ImageId finalId, int width, int height)` to silently replace `db://img/pending_<token>` with `db://img/<finalId>` in the document (preserving undo history and cursor position cleanly) and promote the cached image in `NoteDocument`.
3. **Async Pipeline & Deduplication Wiring (`src/app/SessionController.h`, `src/app/SessionController.cpp`, `src/ui/MainWindow.cpp`):**
   - In `SessionController`: add `submitPendingImage(int tempToken, const QImage& image)` (with configurable `imageDeduplicationEnabled`, default `true` per NFR-13) that dispatches `ImagePipeline::processAndEncode` via `QtConcurrent::run` on a bounded `QThreadPool`, forwards the encoded WebP + SHA-256 to `DatabaseWorker::storeImageAsync(nodeId, tempToken, encoded, dedup)`, and relays `DatabaseWorker::imageStored` via `imageReady(NodeId nodeId, int tempToken, ImageId finalId, int width, int height)` (or `imageInsertFailed`).
   - Wire `NoteEditor::imageInsertRequested` -> `SessionController::submitPendingImage` and `SessionController::imageReady` -> `NoteEditor::resolvePendingImage` (on the matching active or cached `NoteDocument`) in `MainWindow.cpp`, and populate `DocumentSnapshot::imageIds` using `NoteDocument::extractImageIds(html)`.
   - Ensure `CMakeLists.txt` links `Qt6::Concurrent` if not already linked.
4. **Tests (`tests/test_image_insertion.cpp` + `tests/CMakeLists.txt`):**
   - Headless (`QT_QPA_PLATFORM=offscreen`) tests covering Ctrl+V image paste, drag-and-drop (`QImage` and local image file URL), context menu "Insert Image..." callback, async `QtConcurrent::run` -> `DatabaseWorker::storeImageAsync` -> silent replacement of `db://img/pending_<token>` with `db://img/<finalId>`, SHA-256 deduplication (reusing `ImageId` when inserting identical image twice), and `NoteDocument::extractImageIds()`.

## Files Allowed to Create/Edit
- `src/ui/NoteDocument.h`
- `src/ui/NoteDocument.cpp`
- `src/ui/NoteEditor.h`
- `src/ui/NoteEditor.cpp`
- `src/app/SessionController.h`
- `src/app/SessionController.cpp`
- `src/ui/MainWindow.cpp`
- `CMakeLists.txt` (only if `Qt6::Concurrent` needs to be added)
- `tests/test_image_insertion.cpp`
- `tests/CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] Pasting (`Ctrl+V`), dropping (`Drag-and-Drop`), or selecting an image via context menu renders it immediately from RAM (`db://img/pending_<token>`) without blocking the UI thread.
- [ ] `ImagePipeline::processAndEncode` runs asynchronously via `QtConcurrent::run`, persists via `DatabaseWorker::storeImageAsync` with SHA-256 deduplication (NFR-13), and silently replaces the pending URL with `db://img/<finalId>`.
- [ ] `NoteDocument::loadResource()` continues to reject non-`db://img/...` schemes, and saved node snapshots pass accurate `imageIds` for `node_image_refs` sync.
- [ ] Build has 0 errors and 0 warnings; all tests (including `test_image_insertion`) pass (`ctest --preset debug --output-on-failure`).
