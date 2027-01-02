# ADR 0013: Native C++20 Strategy for External Note Importers and Import GUI

* **Status:** Accepted (Deferred — backlog TODO, not yet scheduled)
* **Date:** 2027-01-02
* **Related decisions:** ADR 0001, ADR 0002, ADR 0003, ADR 0011, `FR-23`, `FR-30`, `NFR-02`, `NFR-03`, `NFR-18`, `NFR-23`

## Context
Users migrating from other hierarchical or offline-first note editors (such as CherryTree, Obsidian/Markdown folders, Joplin, Evernote, or Notion exports) need a reliable way to convert their existing notebooks into Simple Text Editor's `.db` vault format while preserving hierarchy, rich text, and embedded images.

A standalone Python converter already exists in `scripts/convert_cherry_tree_ctb_to_simple_text_editor_db.py` as an offline utility for CherryTree `.ctb` databases. Before adding more converters or building an in-app import GUI, the project needs a locked architectural decision on whether in-app importers should shell out to external Python scripts or be implemented natively in C++20.

## Considered Options
1. **Option A — Decoupled Python CLI scripts invoked via `QProcess`:** Faster to prototype, but introduces a runtime dependency on Python, Pillow, and shared libraries (`libwebp`) that conflicts with the lightweight native Arch Linux, portable, and Windows distribution goals (`NFR-03`, `ADR 0011`).
2. **Option B — Native C++20 importers (`src/services/importers/`) with standalone Python scripts strictly as decoupled utilities/prototypes (Chosen):** Keeps zero extra runtime dependencies on Linux and Windows, reuses existing core services directly, and keeps `scripts/` isolated from the CMake build.
3. **Option C — Hybrid:** Formalize an IPC/JSON contract between GUI and CLI scripts for gradual migration. Adds contract and packaging overhead without eliminating the Python dependency in the interim.

## Decision
1. **In-app importers will be implemented natively in C++20** under `src/services/importers/`, behind a common importer contract and registry (e.g., `IImporter` / `ImporterRegistry`) feeding a single shared vault writer.
2. **Reuse existing core components directly** instead of duplicating logic:
   * `ImagePipeline` for aspect-preserving resize (`960×540`), dark-transparent white-background compositing, lossy WebP encoding (`q80`), and SHA-256 hashing.
   * `SqliteConnection` and `DatabaseRepository` for schema `v1`, mandatory PRAGMAs, `nodes_fts`, `node_image_refs`, deduplication, and optional SQLCipher encryption.
   * `HtmlSanitizer` for stripping unsafe tags, scripts, event handlers, and external URLs from imported HTML.
   * `PlatformFs` for atomic `.tmp` + `rename` promotion and owner-only permissions.
3. **Keep `scripts/` decoupled from CMake and the app binary.** Standalone scripts (starting with `scripts/convert_cherry_tree_ctb_to_simple_text_editor_db.py`) remain optional command-line utilities, migration prototypes, and reference implementations of the output `.db` contract — the GUI will **not** invoke Python via `QProcess`.
4. **Target formats (prioritized, non-binding backlog):**
   * **Tier 1 (highest value / low-to-medium complexity):** CherryTree (`.ctb`), Obsidian / generic Markdown folder (`assets/` + `.md`), Joplin (`.jex`), Evernote (`.enex`).
   * **Tier 2 (optional later):** Notion export (`.zip` HTML/Markdown).
   * **Out of scope for now:** Proprietary binary formats such as Microsoft OneNote (`.one`) and cloud-locked ecosystems requiring network APIs.
5. **UI decoupling:** A single `ImportDialog` (accessible from *File → Import...*) discovers formats, extensions, and options from the importer registry and runs the job asynchronously with progress reporting, cancellation, and a post-import summary report.

## Security and Reliability Invariants
* **100% offline (`FR-23` / `NFR-18`):** Never fetch remote images or external resources (`http://`, `https://`, etc.) during import; keep external URLs as plain/safe hyperlinks only.
* **Non-blocking UI (`NFR-02`):** Run parsing, image transcoding, and database writes off the UI thread with cooperative cancellation.
* **Streaming memory discipline:** Process nodes and images sequentially to stay bounded on large multi-hundred-MB source databases.
* **Atomic output:** Write into `<destination>.tmp`, verify `PRAGMA integrity_check`, and atomically promote via `PlatformFs` rename; never mutate or corrupt the source file or an already-open vault on failure/cancellation.
* **Safe input handling:** Reject archive path traversal (`../`), refuse symlinks escaping the selected root directory, and sanitize imported HTML.

## Consequences
* **Positive:** Preserves zero extra runtime dependencies across Arch Linux, Windows, and future portable builds; guarantees identical WebP optimization, schema `v1`, FTS5 indexing, and security invariants as native app usage; keeps existing Python scripts usable immediately without coupling them to the C++ build.
* **Negative:** Higher upfront implementation effort per parser in C++20 (e.g., XML/HTML/Markdown/TAR/ZIP handling without heavy external libraries), and temporary duplication between standalone Python reference scripts and eventual native C++ importers.
