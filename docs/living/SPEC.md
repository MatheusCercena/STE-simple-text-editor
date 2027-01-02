================================================================================
PRE-DEVELOPMENT SPECIFICATION - ULTRA-LIGHTWEIGHT HIERARCHICAL TEXT EDITOR
================================================================================

1. SOFTWARE OVERVIEW
--------------------------------------------------------------------------------
A hierarchical rich text editor (personal notebook), 100% offline with local encryption, developed in C++ with Qt 6 (Qt Widgets) targeting native Arch Linux and native Windows x64 (`ADR 0011`). `v1.0.0` delivered the native Arch Linux release; Linux portable packaging remains deferred to post-`v1.0.0` (ADR 0008), while Windows x64 ships both a self-contained portable `.zip` and a per-user installer (ADR 0011). The primary goal is extreme lightness in CPU, RAM, VRAM, and disk usage, delivering instant responsiveness and zero perceptible micro-stutters.

2. PERSONAS
--------------------------------------------------------------------------------
- Users with limited hardware who need an extremely lightweight, responsive rich text editor without excessive resource consumption.
- Users who organize notes in a hierarchical structure (CherryTree-style), value offline privacy, and prefer a streamlined interface with only essential formatting and image manipulation tools.

================================================================================
3. FUNCTIONAL REQUIREMENTS (FR)
================================================================================

[A. INTERFACE, LAYOUT, AND USABILITY]

FR-01 - Minimalist interface without a menu bar:
  The application must not have a traditional top menu bar (File, Edit, etc.), using only a single toolbar with Google Docs-style buttons for direct and intuitive access.

FR-02 - Hamburger menu on the toolbar:
  The first button on the left of the toolbar must be a hamburger menu containing global actions: new file (create a new encrypted database), open file, save file (forcing immediate write), save as (defaulting to the system Downloads folder), export page to PDF, export database (.db), trash, and settings.

FR-03 - Accessibility rule and click limit:
  The interface must be intuitive, with few configuration options and a strict limit of at most 4 clicks to change any setting or trigger menu items (e.g., 1. click hamburger menu -> 2. Settings -> 3. desired section -> 4. change option). The Settings dialog uses a vertical left navigation rail dividing preferences into sections (`Security`, `Editor`, `Spell Check`, `Storage & Backups`) so every option is reachable directly.

FR-04 - Fixed dark theme (pure black):
  The interface must use dark mode by default with a pure black background (#000000) and high reading contrast, with no options to change the theme or UI colors.

FR-05 - Toolbar pinning:
  The toolbar must include a pin/unpin button to show or hide the bar. When hidden, a mechanism must exist to show it again (a discreet corner button).

FR-06 - Responsive layout and window resizing:
  The layout must support window resizing without breaking text formatting, with an adjustable splitter between the sidebar tree and the editor, adapting toolbar item display (automatic overflow) in narrow windows.

FR-07 - Editing and save status indicator:
  The interface must discreetly display the current document status: pending changes, saving, saved (with timestamp of the last write), or save error.

FR-08 - Three-element layout:
  The interface must consist of 3 elements: a top toolbar (without a separate menu bar) spanning the full width of the window, a left sidebar containing the node hierarchy (and when the current page has headings, displaying the heading index in the lower half of the sidebar), and the main text editing area.

[B. HIERARCHICAL TREE, NODES, AND TRASH]

FR-09 - Hierarchical node organization:
  The left sidebar must display notes organized in a hierarchical tree structure (parent nodes, siblings, and subnodes across multiple levels).

FR-10 - Direct tree operations:
  The tree must support drag-and-drop to reorder or reparent nodes (with cycle protection), plus commands to expand all and collapse all. All tree mutations must preserve the expansion state of all unaffected nodes without automatically collapsing expanded branches.

FR-11 - Node context menu (sidebar):
  Right-clicking a node in the tree must open a menu with:
  - Add node (sibling)
  - Add child (subnode)
  - Rename node (also accessible via F2)
  - Duplicate node and its subtrees
  - Copy node (`Ctrl+C` when tree has focus)
  - Cut node (`Ctrl+X` when tree has focus; visually dimmed while pending paste)
  - Paste node (`Ctrl+V` when tree has focus; pastes as child of the target node, or at root from the empty-area menu; disabled when clipboard is empty or pasting a cut node into itself/descendant)
  - Move 1 level up (make it a sibling of its parent; disabled at root)
  - Move 1 level down (make it a child of the immediately preceding sibling; disabled if there is no sibling above)
  - Delete (move to trash, with simple confirmation)
  - Delete permanently (irreversible deletion, with double confirmation)
  Executing any context menu action or tree mutation must preserve the expansion state of all unaffected nodes (no automatic collapsing). Copy-paste creates a deep copy of the subtree (content, image references, FTS5 entries) and keeps the copied node in the clipboard for repeated pastes; cut-paste moves the node with cycle protection and clears the clipboard.

FR-12 - Trash with configurable retention:
  Soft-deleted nodes must go to an internal trash with a configurable retention period of X days. The trash must be accessible from the menu to restore nodes or empty it manually. After X days, permanent deletion occurs automatically when opening the database.

[C. TEXT EDITOR, FORMATTING, AND PRODUCTIVITY]

FR-13 - Essential text formatting:
  The editor must strictly include only essential features, always visible (except when hidden by layout resizing) and grouped by section:
  - Basic actions: copy, cut, paste, undo (Ctrl+Z), and redo (Ctrl+Y) (undo and redo restricted to edits inside the current page, excluding sidebar tree hierarchy) also available on the toolbar
  - Typography: font selector (from the curated list), font size, heading styles (e.g., H1, H2, H3 to drive the automatic index)
  - Character style: bold, italic, underline, text color, highlight/background color, toggle uppercase/lowercase
  - Paragraph: alignment (left, center, right, justify), increase and decrease paragraph indent
  - Lists: bullets, arrows, and/or numbered list, switchable via a dropdown arrow next to the button
  - Text zoom: view scale adjustment from 50% to 200%
  - Click-to-end-of-line: clicking in empty space past the last character of any visual line places the text caret at the end of that line (supporting Shift+click selection).

FR-14 - Limited font pack (amended by ADR 0006):
  The font selector must offer a lean, curated set of 1 font per category across 3 categories — sans-serif (`Noto Sans`), serif (`Noto Serif`), and monospace (`Noto Sans Mono`) — with DejaVu and generic system fallbacks (`DejaVu Sans`/`sans-serif`, `DejaVu Serif`/`serif`, `DejaVu Sans Mono`/`monospace`). The `cursive` category is removed. Fonts are not embedded in the executable or committed to the repository: native Arch Linux builds (`v1.0.0`) resolve system fonts (declared in `PKGBUILD`). Portable-mode loading of `.ttf`/`.otf` files from an adjacent `<applicationDirPath>/fonts/` folder via `QFontDatabase::addApplicationFont()` is deferred to post-`v1.0.0` (ADR 0008; runtime helper already exists in `FontRegistry`). Default new-note typography is `Noto Sans` at `11 pt` (zoom default `100%`, step `10%`, range `50%`–`200%`).

FR-15 - Default paste mode (plain text by default):
  When pasting external text/HTML (Ctrl+V), the default behavior must be pasting without formatting (plain text only). Settings (`Editor` section) must provide a persisted default paste mode selector offering:
  - `Plain text (no formatting)` (default): strips HTML formatting and embedded HTML images (standalone clipboard `QImage` / local image files continue to work per `FR-21`).
  - `Rich text (with images)`: automatically inserts HTML sanitized for the `#000000` pure-black theme (`NFR-18`), importing offline `data:image/...` base64 images and local image files via the WebP pipeline while never fetching external URLs (`FR-23`).
  - `Ask each time`: prompts the user whether to paste with sanitized rich formatting (and offline images) or as plain text.

FR-16 - Curated special character insertion:
  The editor must provide a quick, lean picker containing only a curated set of 150 to 200 useful special characters (e.g., arrows, math symbols, and common bullets), without loading full Unicode maps.

FR-17 - Automatic page heading index:
  The editor must automatically generate an index (table of contents) based on the headings present in the current page, allowing quick navigation to each section without excessive scrolling in long notes.

FR-18 - Editor context menu (text and image):
  Right-clicking after selecting text or an image must open a context menu tailored to the selected element (formatting and editing shortcuts for text; edit, crop, aspect ratio, and delete actions for images).

FR-19 - Lightweight spell checker:
  The editor must provide lightweight spell checking with a quick toggle button directly on the toolbar.

FR-20 - Integrated toolbar search:
  The toolbar must include a search field covering title and body text, with quick scope switching between "current node" and "all nodes", dynamically showing buttons to jump to the next and previous match.

[D. IMAGE HANDLING]

FR-21 - Inserting and handling inline images:
  The editor must allow inserting images inline with text (via Ctrl+V paste, drag-and-drop, or file selection via the context menu).

FR-22 - Image resizing and basic editing:
  Each inserted image must support:
  - Interactive resizing by dragging image edges/handles
  - An edit image action to crop and change aspect ratio
  - Opening in a separate window for zoomed viewing

[E. PERSISTENCE, SECURITY, BACKUP, AND EXPORT]

FR-23 - 100% offline operation:
  The application must make zero network connections, telemetry calls, update checks, or remote resource/image loads.

FR-24 - Optional password-encrypted database & onboarding:
  Notebook data is stored locally in a SQLCipher/SQLite database. On initial launch (when no last-used database exists) and on New File, the application prompts whether to encrypt the database with a password (minimum 4 characters, up to 16) or keep it without a password (clearly noting it can be encrypted later via Settings -> Encrypt vault with password), then prompts whether to save in the default user data folder (~/.local/share/<app-name>) or a custom folder, seeding a welcome note ("My first note") demonstrating toolbar features. Subsequent launches automatically reopen the last-used database (prompting for the password with retry on wrong password if encrypted). Save As prompts whether to save the copy with or without a password, and Settings supports encrypting an unencrypted vault or changing an existing password.

FR-25 - Auto-save every 1 minute:
  The application must automatically save pending changes every 1 minute (in addition to saving when switching nodes, minimizing, and closing).

FR-26 - Automatic backups:
  The application must create up to 2 automatic backup copies of the database on every close with configurable rotation.

FR-27 - Export node to PDF:
  Must allow exporting the current node to a PDF file while preserving text formatting and images, automatically converting to a white background and dark text on export (adjusting light colors to legible tones on white).

FR-28 - Export database:
  Must allow exporting the full database (text + images + hierarchy) packaged as a `.db` file (ensuring pending data is flushed/consolidated before export).

FR-29 - Portable release mode [Deferred to post-v1.0 — see ADR 0008]:
  Deferred from `v1.0.0` (native Arch Linux release only). When resumed post-`v1.0.0` (target: `v1.1.0`), the application will provide a self-contained portable version where the executable, required libraries, settings, dictionaries, and backups all reside inside the program root directory (for USB drives), in addition to native builds integrated into Arch Linux. See `docs/working/archive/M6_PORTABLE_HANDOFF.md`.

FR-30 - External note importers and import GUI [Deferred / Backlog TODO — see ADR 0013]:
  Allow importing external note databases/exports into a new Simple Text Editor `.db` vault (optionally encrypted) through native C++20 importers (`src/services/importers/`) and a single *File → Import...* GUI dialog:
  - Preserve node hierarchy, sibling order, titles, timestamps (when available), and safe rich-text formatting, falling back cleanly to escaped plain text for unsupported syntaxes.
  - Route all embedded/local images through `ImagePipeline` (max `960×540`, white-background heuristic, lossy WebP `q80`, SHA-256 deduplication) and populate `node_image_refs` and `nodes_fts` atomically.
  - Candidate formats (non-binding backlog): CherryTree (`.ctb`), Obsidian / generic Markdown folder, Joplin (`.jex`), Evernote (`.enex`), and optionally Notion export (`.zip`).
  - Show progress, allow cooperative cancellation, and display a summary report (nodes converted, images stored/deduplicated/skipped, warnings).
  - Decoupled Python CLI scripts under `scripts/` (starting with `convert_cherry_tree_ctb_to_simple_text_editor_db.py`) remain standalone utilities/reference implementations and are not invoked by the app binary.

================================================================================
4. NON-FUNCTIONAL REQUIREMENTS (NFR) AND ARCHITECTURE GUIDELINES
================================================================================

[A. TECHNOLOGY STACK, BUILD, AND ARCHITECTURE]

NFR-01 - Language, graphics toolkit, and rendering engine:
  - Language: C++20 (or C++17), compiled with GCC, Clang, or MSVC 2022 (`ADR 0011`) with optimizations (-O2/-O3 and LTO in release).
  - UI: Qt 6 strictly using the Qt Widgets module (CPU-first raster engine via QPainter), avoiding Qt Quick/QML and Qt WebEngine to keep RAM usage minimal and 3D/VRAM context initialization near zero.
  - Build system: CMake + Ninja (with `vcpkg` manifest dependencies on Windows MSVC).

NFR-02 - Modular architecture and design patterns:
  - Layered separation: UI (Qt Widgets) -> Model/View -> Services (Editor, Images, Backup, Export) -> Persistence (C++ SQLCipher wrapper).
  - Qt Model/View pattern (QAbstractItemModel + QTreeView) instead of QTreeWidget, avoiding duplicate tree data in memory.
  - RAII for deterministic management of SQLite connections, prepared statements, file locks, and sensitive RAM buffers.
  - Event-driven concurrency: Main Thread exclusively for UI; a dedicated Worker Thread for SQLCipher reads/writes (Producer-Consumer queue pattern); QtConcurrent::run (bounded QThreadPool) for image compression/decoding and CPU-heavy tasks.

NFR-03 - Lightweight dependency and resource philosophy:
  - Strict preference for lightweight native C/C++ libraries, contiguous data structures (std::vector, QHash, QCache), and minimalist SVG vector icons embedded via Qt Resource System (qrc).
  - Installed mode (`v1.0.0`) follows Linux XDG standards (`QStandardPaths`) for file-backed INI settings (`QSettings::IniFormat`), default vaults, and backups.
  - [Deferred to post-v1.0 — see ADR 0008] Portable mode detected via a local marker (`portable.flag` in the binary directory via `QCoreApplication::applicationDirPath()`), routing settings (INI-format `QSettings`) and backups to the root folder.

[B. PERFORMANCE, FLUIDITY, AND MEMORY MANAGEMENT]

NFR-04 - Extreme lightness and zero micro-stutters (Primary Requirement):
  - Minimal CPU (~0% idle), RAM, VRAM, and disk I/O usage.
  - Zero UI Thread blocking during app startup, node navigation, typing, image pasting/compression, and auto-saves.
  - Debouncing for continuous operations (incremental search: ~150-200 ms; heading index rebuild: ~300 ms; spell checking restricted to visible/modified blocks).
  - Instant UI transitions with animations disabled globally across the Qt 6 Widgets interface (including tree expand/collapse, menus, tooltips, combo boxes, and window/widget transitions).

NFR-05 - Dirty Tracking (incremental saving):
  - Track changes via per-node state flags (isDirty) and structural tree flags (connected to QTextDocument::contentsChanged).
  - The 1-minute auto-save cycle writes to the database only when actual changes exist, updating only modified records (4 KB pages).

NFR-06 - Hard-capped page cache:
  - LRU (Least Recently Used) eviction policy using QCache (or std::list + std::unordered_map) with a hard cap in bytes or page count (e.g., max 10 pages or 15 MB) to speed up switching between recent nodes without unbounded RAM growth.

[C. DATABASE, ENCRYPTION, AND DATA STRUCTURES]

NFR-07 - Encrypted database and native access:
  - Engine: SQLCipher 4.x linked against OpenSSL 3.x+ (libcrypto) with 4 KB page-level encryption (AES-256-CBC + HMAC-SHA512 accelerated by AES-NI hardware, PBKDF2-HMAC-SHA512 KDF).
  - Integrated via SQLCipher's native C API wrapped in C++ RAII classes (no QtSql/QVariant), eliminating copy overhead on image BLOBs.
  - Mandatory PRAGMAs:
      PRAGMA page_size = 4096;
      PRAGMA journal_mode = WAL; (concurrent non-blocking reads and writes)
      PRAGMA synchronous = NORMAL;
      PRAGMA foreign_keys = ON;
      PRAGMA secure_delete = ON; (overwrites deleted data in the file)
      PRAGMA busy_timeout = 3000;
  - Keep a single connection open during the active session (avoids re-running the KDF on every query).

NFR-08 - Data modeling and N-ary tree:
  - In-memory structure: lightweight N-ary tree loaded lazily with metadata only (id, parent_id, sort_order, title, is_deleted, deleted_at).
  - SQL schema decoupled into separate tables:
      1. nodes (tree metadata, composite index on parent_id + sort_order)
      2. node_contents (node_id, content_html, content_plain)
      3. node_images (id, hash, webp_blob, width, height)
      4. node_image_refs (node_id, image_id) - supports safe deduplication
      5. nodes_fts (FTS5 virtual table synchronized with title + content_plain)
  - Global search via SQLite FTS5, searching thousands of encrypted notes in milliseconds without loading text into RAM and without false positives in HTML tags.

NFR-09 - In-memory heading indexing:
  - Lightweight structure based on a sorted linear vector (std::vector<HeadingEntry> containing blockNumber, level, and text), rebuilt with debounce from the current QTextDocument blocks. Provides O(1) indexed access, strong L1 cache locality, and direct jumping via findBlockByNumber().

[D. IMAGE PIPELINE AND OPTIMIZATION]

NFR-10 - Adaptive compression and downscaling with libwebp:
  - Library: libwebp (native C API, without relying on default QImage::save()).
  - Pre-compression downscaling using QImage::scaled() with Qt::KeepAspectRatio and Qt::SmoothTransformation capped at 960x540px (never upscale smaller images).
  - Unified lossy WebP compression (default quality 80) applied to images of all sizes — including small images — to minimize encrypted storage and RAM footprint across the vault (with fast YUV conversion by default after A/B profiling; sharp YUV remains configurable in ImagePipeline::Options).
  - Background heuristic: When pasting/inserting an image with transparency, run a heuristic analyzing the image to decide whether to apply a white background so predominantly dark images do not become partially invisible on a black background.

NFR-11 - Non-blocking asynchronous insertion:
  - When pasting/inserting an image, display it immediately from the RAM buffer while a background thread (QtConcurrent::run) runs downscaling + libwebp compression and forwards the resulting BLOB to the SQLCipher Worker Thread.

NFR-12 - Viewport-based lazy loading and RAM image cache:
  - Always store width and height in the HTML tag (<img src="db://img/ID" width="W" height="H">) and intercept via QTextDocument::loadResource().
  - Return lightweight placeholders at the exact dimensions for all images when opening the page (preventing scrollbar jumps).
  - Monitor scrolling (QScrollBar::valueChanged) to decode and load from SQLCipher only images inside the visible area (+ 1 screen margin), using WebP display-scaled decoding when rendered smaller than stored dimensions and unloading distant images as needed.
  - Decoded image RAM cache via QCache<ImageId, QImage> with a configurable hard cap of 15 MB (recommended range: 10-15 MB), fully cleared when switching nodes.

NFR-13 - Hash-based image deduplication (optional/configurable):
  - Compute SHA-256 hash of image bytes (via OpenSSL EVP_Digest or QCryptographicHash, with no extra dependencies) before storing.
  - If the hash already exists in node_images, reuse the image_id via node_image_refs. The BLOB is removed from the database only when its reference count reaches zero after permanent deletion.

NFR-14 - Display version vs. original image:
  - Always render the editor using the compressed WebP BLOB.
  - Store only the optimized WebP in SQLCipher inside node_images, and open that same WebP in the zoom window when clicked.

[E. SECURITY, INTEGRITY, AND RELIABILITY]

NFR-15 - Single-instance file lock:
  - Use QLockFile tied to the path of the opened database file, preventing two instances from opening and corrupting the same database simultaneously.

NFR-16 - Secret hygiene in RAM:
  - Store passwords and derived keys only in mutable buffers wrapped in RAII classes (e.g., dedicated std::vector<char>/QByteArray), zeroing memory immediately after use with OPENSSL_cleanse() or explicit_bzero().
  - Use mlock() on POSIX or VirtualLock() on Windows (`ADR 0011`) when permitted by the OS on key buffers to reduce the risk of leaking secrets to swap space.

NFR-17 - Resource optimization on minimize (light hibernation):
  - When detecting window minimization (QEvent::WindowStateChange), do not close the SQLCipher connection or discard page/image caches, preserving instant return on Alt+Tab.
  - Run a quick preventive flush on the Worker Thread if there are pending changes (isDirty == true), avoiding data loss while minimized.
  - Pause the auto-save timer (1 min) and any idle background tasks, automatically resuming them when the window becomes active again (Qt Widgets already pauses paint events when minimized, keeping CPU at 0%).
  - Call sqlite3_db_release_memory(db) to return free pages from SQLite's internal pager to the OS without closing the session.
  - Password re-authentication is required only when closing and reopening the application.

NFR-18 - Blocking external resources and HTML sanitization:
  - QTextDocument::loadResource() must strictly accept only internal schemes (db://img/...), blocking any HTTP/HTTPS/file:// access attempt.
  - When optionally pasting rich text, sanitize HTML to keep only tags and properties supported by the editor (stripping scripts, external CSS, and background colors incompatible with the pure black theme).

NFR-19 - Integrity checks and safe backups (without degrading performance):
  - On each save: verify the COMMIT return code and rely on SQLCipher's per-page cryptographic authentication (HMAC-SHA512), avoiding a full PRAGMA integrity_check every minute (which would cause stutters).
  - On open/close (or periodically): run PRAGMA quick_check (lightweight) and provide full verification on demand (PRAGMA integrity_check).
  - Automatic backups (max 2) generated via the SQLite Online Backup API (sqlite3_backup_init/step) or VACUUM INTO, ensuring a consistent encrypted copy even with WAL active.
  - Always write the new backup to a temporary file (.tmp) and replace the old backup only via atomic file replacement (`rename()` on POSIX, `MoveFileExW` with `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH` on Windows per `ADR 0011`) after flushing to disk, so a power outage mid-backup never destroys the previous copy.

[F. AUXILIARY LIBRARIES FOR SPECIFIC FEATURES]

NFR-20 - Recommended libraries per module:
  - Spell checker: libhunspell (C++, system dictionaries under `/usr/share/hunspell` on Arch, `<appDir>/dictionaries` and `<AppDataLocation>/dictionaries` on all platforms; bundled dictionaries included in Windows distributions per `ADR 0011`), integrated via on-demand QSyntaxHighlighter.
  - PDF export: native Qt 6 (QPdfWriter / QPrinter in PdfFormat mode + QTextDocument::print()), with no external dependencies.
  - .db export: execute PRAGMA wal_checkpoint(TRUNCATE) before packaging the .db file.
  - Image crop/aspect-ratio editor: custom modal Qt Widgets widget (QPainter + QRubberBand / custom handles over QPixmap), keeping zero heavy external dependencies (no OpenCV).

[G. TYPOGRAPHY AND INTERNAL STYLING]

NFR-21 - Default line spacing:
  - Define a fixed line-spacing constant (e.g., 125% / 1.25x via QTextBlockFormat::setLineHeight(..., QTextBlockFormat::ProportionalHeight)), since it is not configurable from the toolbar.

[H. DEBUGGING, PROFILING, AND BENCHMARKING]

NFR-22 - Hardware instrumentation and benchmarking during development:
  - CPU and UI frame micro-stutters: Tracy Profiler (real time) and Linux perf + Hotspot (flamegraphs).
  - RAM and leaks: Heaptrack, Valgrind (Massif/Memcheck), and debug builds with AddressSanitizer (ASan) + UndefinedBehaviorSanitizer (UBSan).
  - Disk I/O: iotop, strace (fsync/write counts during auto-save), and SQLite internal metrics (sqlite3_db_status).
  - GPU/VRAM: radeontop / intel_gpu_top / nvidia-smi to validate residual usage of the Qt Widgets raster backend.
  - Automated microbenchmarks using `Qt6::Test` (`tests/bench_performance.cpp`, see ADR 0010; avoids external benchmark packages) for libwebp compression, opening a 10,000+ node tree, and FTS5 search latency.

NFR-23 - External import safety, offline isolation, and streaming constraints [Deferred / Backlog TODO — see ADR 0013]:
  - 100% offline: never fetch remote images or external URLs during import (`FR-23`, `NFR-18`).
  - Zero extra runtime dependencies: in-app importers run natively in C++20 and must not shell out to Python or external converter binaries (`NFR-03`, `ADR 0013`).
  - Non-blocking and bounded RAM: execute off the UI thread with cooperative cancellation, processing nodes and images sequentially (streaming) so large source databases (100+ MiB) do not exhaust RAM.
  - Atomic integrity: write to `<destination>.tmp`, verify `PRAGMA integrity_check`, and atomically promote via `PlatformFs` rename; never mutate the source file or corrupt an existing vault on error/cancel.
  - Input hardening: sanitize imported HTML via `HtmlSanitizer`, reject archive path traversal (`../`), and ignore symlinks escaping the selected root directory.
