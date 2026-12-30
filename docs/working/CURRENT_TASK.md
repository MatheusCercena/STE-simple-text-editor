# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M4.4`
- **Title:** Implement `PdfExporter` (white background / dark text conversion, FR-27) and `DatabaseExporter` (WAL checkpoint + export, FR-28)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/services/PdfExporter.h`, `src/services/DatabaseExporter.h`, `src/persistence/DatabaseWorker.h`, `src/persistence/DatabaseWorker.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow_Session.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/persistence/SqliteConnection.h`, `src/ui/MainToolbar.h`, `src/ui/NoteEditor.h`, `src/ui/NoteDocument.h`, `src/app/SessionController.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-27`, `FR-28`, `NFR-20`), `CMakeLists.txt` (`STE_SERVICE_SOURCES`, `Qt6::PrintSupport` / `QPdfWriter`), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **`PdfExporter` Implementation (`src/services/PdfExporter.h`, `src/services/PdfExporter.cpp`, `CMakeLists.txt`):**
   - Implement `PdfExporter::exportNodeToPdf(const QTextDocument& sourceDoc, const QString& outputPath)` using native Qt 6 `QPdfWriter` + cloned `QTextDocument::print()` (no external dependencies, NFR-20).
   - Clone the document (including preserving formatting, fonts, lists, alignment, and embedded `db://img/...` `QTextDocument::ImageResource` entries) without mutating the live dark-theme editor document.
   - Convert the cloned document's palette/colors for white paper: default white background, dark default text (`#111111` / `#1A1A1A`), and transform light foreground colors (high luminance) into legible dark tones on white while adjusting dark highlight/background colors so contrast remains readable on white (FR-27).
   - Write to `<outputPath>.tmp` and promote via atomic `rename()` (cleaning up `.tmp` on failure).
   - Register `src/services/PdfExporter.h` and `src/services/PdfExporter.cpp` under `STE_SERVICE_SOURCES` in `CMakeLists.txt`.
2. **`DatabaseExporter` & Worker Hook (`src/services/DatabaseExporter.h`, `src/services/DatabaseExporter.cpp`, `src/persistence/DatabaseWorker.h`, `src/persistence/DatabaseWorker.cpp`, `CMakeLists.txt`):**
   - Implement `DatabaseExporter::exportDatabase(const QString& sourceDbPath, const QString& outputPath)` performing a safe, atomic file export (`.tmp` + `fsync` + `rename()`, preventing self-overwrite when source and destination resolve to the same file, cleaning up `.tmp` on error, owner-only permissions).
   - Add `DatabaseWorker::exportDatabase(const QString& outputPath)` slot and `databaseExported(bool ok, const QString& outputPath, const QString& error)` signal: runs `PRAGMA wal_checkpoint(TRUNCATE)` on the Worker Thread before calling `DatabaseExporter::exportDatabase(m_dbPath, outputPath)` (FR-28, NFR-20).
   - Register `src/services/DatabaseExporter.h` and `src/services/DatabaseExporter.cpp` under `STE_SERVICE_SOURCES` in `CMakeLists.txt`.
3. **`MainWindow` Export Wiring (`src/ui/MainWindow.h`, `src/ui/MainWindow_Session.cpp`):**
   - Wire `MainToolbar::exportPdfRequested()` and `MainToolbar::exportDatabaseRequested()` in `MainWindow` with an injectable `SaveFileCallback` (defaulting to `QFileDialog::getSaveFileName`) so offscreen tests can trigger both flows without blocking modal dialogs.
   - Ensure pending edits are flushed (`SessionController::flushNow()`) before exporting the `.db` file (FR-28).
4. **Unit & Integration Tests (`tests/test_exporters.cpp`, `tests/CMakeLists.txt`):**
   - Register `test_exporters` in `tests/CMakeLists.txt` with `QT_QPA_PLATFORM=offscreen`.
   - Test `PdfExporter::exportNodeToPdf()`: non-empty valid `%PDF-` file created, light/white text and colored spans adjusted to legible dark tones without mutating the source `QTextDocument`, embedded image preserved, and invalid path returns error without leaving `.tmp`.
   - Test `DatabaseExporter::exportDatabase()` and `DatabaseWorker::exportDatabase()` (via `QSignalSpy`): WAL changes flushed/checkpointed into exported `.db`, exported `.db` opens with original passphrase and passes `PRAGMA quick_check` with intact nodes/content, fails with wrong passphrase, and rejects self-overwrite.

## Files Allowed to Create/Edit
- `CMakeLists.txt`
- `src/services/PdfExporter.h`
- `src/services/PdfExporter.cpp`
- `src/services/DatabaseExporter.h`
- `src/services/DatabaseExporter.cpp`
- `src/persistence/DatabaseWorker.h`
- `src/persistence/DatabaseWorker.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow_Session.cpp`
- `tests/CMakeLists.txt`
- `tests/test_exporters.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `PdfExporter::exportNodeToPdf()` exports a valid PDF with white background, legible dark text (converting light colors), preserved formatting/images, and zero mutation of the source document (FR-27, NFR-20).
- [ ] `DatabaseExporter::exportDatabase()` + `DatabaseWorker::exportDatabase()` checkpoints WAL (`TRUNCATE`) and produces an intact, encrypted `.db` copy atomically (FR-28, NFR-20).
- [ ] `MainWindow` wires both hamburger-menu export actions cleanly without blocking the UI thread on DB export.
- [ ] `tests/test_exporters.cpp` passes; build has 0 errors and 0 warnings; all tests pass.
