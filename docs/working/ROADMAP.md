# ROADMAP — Milestones and Vertical Slices

> **Rule:** Each subtask should cover at most 1–3 production components, keep the project compiling (`cmake --build`) and passing tests (`ctest`), and end in a clean commit followed by `/clear`.
> **Size & Refactoring Rule:** Run a file-size audit (`wc -l`) at each milestone close (and when planning tasks) and insert a dedicated `refactor` task (e.g., `M2.x-refactor`) before new features whenever a file meets the refactoring criterion in `docs/living/CONVENTIONS.md` (extracting `SidebarWidget` / `SessionController`, splitting `.cpp` files by subdomain `ClassName_Subdomain.cpp`, or segmenting `CMakeLists.txt` source lists by layer). Natural checkpoints to evaluate without changing task scope: `SessionController` extraction before/during `M2.4`, `SidebarWidget` extraction before `M2.5`, and subdomain splits for `DatabaseRepository` / `NoteEditor` if triggered during `M3`–`M4`.

---

## M0 — Walking Skeleton & Infrastructure (`v0.0.1-setup`)
- [x] **M0.1:** Configure `CMakeLists.txt`, `CMakePresets.json` (`debug`, `release`, `portable`), `.gitignore`, `.clang-format`, `.clang-tidy`, and `.editorconfig`.
- [x] **M0.2:** Create base headers (`.h`) in `src/utils/`, `src/persistence/`, `src/services/`, `src/models/`, and `src/ui/` per the contracts in `ARCHITECTURE.md`.
- [x] **M0.3:** Create `src/main.cpp` with a pure-black `MainWindow` (`#000000`) linking Qt 6 Widgets + SQLCipher + OpenSSL + `libwebp` + `libhunspell`.
- [x] **M0.4:** Configure `tests/` with 1 minimal test running via `ctest` *(done: `tests/test_smoke.cpp` passing)* and create tag `v0.0.1-setup`.

## M1 — Encrypted Persistence & Hierarchical Tree (`v0.1.0-alpha.1`)
- [x] **M1.1:** Implement `SecureBuffer` (`OPENSSL_cleanse` + best-effort `mlock`) and `SingleInstanceLock` (`QLockFile`) with unit tests.
- [x] **M1.2:** Implement `SqliteConnection` (RAII SQLCipher, mandatory PRAGMAs, `rekey`, `quick_check`, `releaseMemory`) with tests.
- [x] **M1.3:** Implement `DatabaseRepository` (schema v1, node CRUD, FTS5, trash with retention and purge) with tests.
- [x] **M1.4:** Implement `DatabaseWorker` (`QThread` Producer-Consumer) and `PasswordDialog` (create/open vault).
- [x] **M1.5:** Implement `NodeTreeModel` (`QAbstractItemModel`, lazy metadata loading, cycle protection) + `QTreeView` in the sidebar.
- [x] **M1.6a:** Implement `NodeTreeModel` drag-and-drop / inline rename and `MainWindow` sidebar context menu (FR-11), F2 rename, and expand/collapse all (FR-10).
- [x] **M1.6b:** Add async tree/trash mutation slots to `DatabaseWorker`, implement `TrashDialog` (FR-12), and wire `MainWindow` persistence + milestone tag `v0.1.0-alpha.1`.
- [x] **M1.7:** Preserve sidebar tree expansion state across all mutations and context-menu actions, disable UI animations globally (ADR 0005), and add offscreen tests.

## M2 — Text Editor, Layout & Auto-Save (`v0.2.0-alpha.1`)
- [x] **M2.1:** Implement 3-element layout (FR-08), responsive splitter (FR-06), `#000000` theme (FR-04), and single toolbar with hamburger menu and pin button (FR-01, FR-02, FR-05).
- [x] **M2.2:** Implement `NoteEditor` + `NoteDocument` (1.25x line spacing, bundled fonts FR-14, zoom 50–200%, page-scoped Undo/Redo).
- [x] **M2.3a:** Implement `HtmlSanitizer` and `NoteEditor` safe plain-text paste + optional sanitized HTML paste hook (FR-15, NFR-18).
- [x] **M2.3b:** Wire essential formatting actions on `MainToolbar` and `NoteEditor` (FR-13: basic actions, typography, character style, paragraph, lists, zoom).
- [x] **M2.4-refactor:** Extract `SidebarWidget` (`src/ui/`) from `MainWindow` (sidebar tree view, context menu, F2 rename, expansion-state preservation, heading index container) and segment `CMakeLists.txt` source lists by layer (CONVENTIONS.md §2.1).
- [x] **M2.4a:** Implement `NoteCache` (LRU 10 pages / 15 MB) and `SessionController` (`src/app/`: note switching, `isDirty` tracking, 1-minute auto-save timer, FR-07 save status state machine, and NFR-17 minimize/restore hibernation hooks) with unit tests.
- [x] **M2.4b:** Wire `SessionController` into `MainWindow` (node selection, `changeEvent` light hibernation NFR-17, `closeEvent` flush) and add the discreet save status indicator (FR-07) with offscreen tests.
- [x] **M2.5-refactor:** Split `MainToolbar.cpp` (1055 lines) by subdomain (`MainToolbar.cpp`, `MainToolbar_Sections.cpp`, `MainToolbar_Icons.cpp`) to keep UI files within the `CONVENTIONS.md` §2.1 target range before adding new toolbar controls.
- [x] **M2.5a:** Implement `HeadingIndex` (300 ms debounce, lower half of the sidebar, FR-17) and wire heading navigation to `NoteEditor` with offscreen tests.
- [x] **M2.5b:** Implement curated special-character picker (FR-16, 150–200 symbols) in `MainToolbar` and `NoteEditor` with offscreen tests, and create milestone tag `v0.2.0-alpha.1`.

## M3 — WebP Image Pipeline & Lazy Loading (`v0.3.0-alpha.1`)
- [x] **M3.0-refactor:** Split `DatabaseRepository.cpp` (1449 lines) by subdomain (`DatabaseRepository_Schema.cpp`, `DatabaseRepository_Nodes.cpp`, `DatabaseRepository_Trash.cpp`, `DatabaseRepository_Images.cpp`, `DatabaseRepository_Search.cpp`) per `CONVENTIONS.md` §2.1 before M3 image persistence work.
- [x] **M3.1:** Implement `ImagePipeline` (`libwebp` C API, max 1280px downscale, `use_sharp_yuv = 1`, adaptive heuristic + white background on dark transparency) with tests.
- [x] **M3.2-refactor:** Split `NoteEditor.cpp` (925 lines) by subdomain (`NoteEditor.cpp`, `NoteEditor_Formatting.cpp`, `NoteEditor_Zoom.cpp`) per `CONVENTIONS.md` §2.1 before adding async image insertion, lazy loading, and interactive resizing.
- [x] **M3.2:** Implement asynchronous insertion (`QtConcurrent::run` + SHA-256 + deduplication NFR-13) via Ctrl+V, Drag-and-Drop, and context menu.
- [x] **M3.3-refactor:** Split `MainWindow.cpp` (814 lines) by subdomain (`MainWindow.cpp`, `MainWindow_Worker.cpp`, `MainWindow_Session.cpp`) per `CONVENTIONS.md` §2.1 before M3.3 lazy loading and M3.4/M4.x wiring.
- [x] **M3.3:** Implement viewport-based lazy loading (`QScrollBar::valueChanged`), exact placeholders in `loadResource()`, and `QCache<ImageId, QImage>` (30–50 MB).
- [x] **M3.4a:** Implement interactive handle-based image resizing in `NoteEditor` (selection outline, drag handles, aspect-ratio preservation, undoable resize, context-menu hooks for edit/zoom, FR-22).
- [x] **M3.4b:** Implement modal crop/aspect-ratio dialog (`QPainter`) and zoom viewer window (FR-22, NFR-14), wire them into `NoteEditor`, and create milestone tag `v0.3.0-alpha.1`.

## M4 — FTS5 Search, Spell Check, Backups & Export (`v0.4.0-alpha.1`)
- [x] **M4.1:** Implement integrated toolbar search (150–200 ms debounce, current node vs. all nodes via FTS5, next/previous buttons, FR-20).
- [x] **M4.2:** Implement `SpellChecker` (`libhunspell` via on-demand `QSyntaxHighlighter` + toolbar toggle button, FR-19).
- [x] **M4.3:** Implement `BackupService` (Online Backup API, up to 2 rotated copies, `.tmp` + atomic `rename()`, FR-26/NFR-19).
- [x] **M4.4:** Implement `PdfExporter` (white background / dark text conversion, FR-27) and `DatabaseExporter` (WAL checkpoint + export, FR-28).
- [x] **M4.4b:** Wire real vault lifecycle in `main.cpp` and `MainWindow` (permanent `DatabaseWorker` outside `--demo`, `PasswordDialog`, `SingleInstanceLock`, and hamburger menu `New File`, `Open File`, `Save As` actions).
- [x] **M4.5:** Implement Settings dialog (strict <= 4 clicks limit, FR-03), Encrypt Vault with Password (for unencrypted saves) / Change Password, Lock Session, and spell-check language selector (switch between installed Hunspell dictionaries + short Arch Linux install guide).
- [x] **M4.6:** Milestone M4 review (file-size audit, ASan/UBSan verification, manual user validation and adjustments, and explicit user confirmation before tagging `v0.4.0-alpha.1`).

## M5 — Performance, Memory Optimization & QA Stress Testing (`v0.5.0-beta.1`)
> **Execution Playbook:** Follow `docs/working/M5_PERF_PLAYBOOK.md` for invariants, build flags, metrics, and per-subtask execution criteria. Archive `M5_PERF_PLAYBOOK.md` and `PERF_BASELINE.md` into `docs/working/archive/` upon completing `M5.5`.
- [x] **M5.1:** Configure/verify profiling and sanitizer build presets (`debug-asan` with ASan/LSan/UBSan and profiling-ready release symbols) plus automated CLI profiling scripts (`scripts/profile_memory.sh` wrapping `heaptrack` + `heaptrack_print`).
- [x] **M5.2:** Implement a deterministic, seeded `QtTest` offscreen QA soak test (`test_qa_soak`) exercising realistic mixed UI workflows (tree CRUD, rapid note switching, typing, Undo/Redo, spell-check toggle + `suggest()` corrections, FTS5 search, image insert/resize, minimize/restore hibernation) with warmup + multi-iteration `VmRSS` plateau checks and leak verification under ASan/LSan.
- [x] **M5.3:** Implement automated microbenchmarks and hardware profiling per `NFR-22` (10,000+ node tree load/navigation, FTS5 search latency, `libwebp` encode/decode, cold startup time, `perf` CPU hotspots, `strace` auto-save disk I/O / `fsync` counts, `sqlite3_db_status`, `radeontop` VRAM) and capture a baseline report.
- [x] **M5.4a:** Extract shared `#if defined(__GLIBC__)` allocator tuning helper (`src/utils/MemoryTuning.{h,cpp}` with `M_ARENA_MAX=2` + `M_MMAP_THRESHOLD` and quiescent `malloc_trim(0)`), wire it into `src/main.cpp`, `tests/test_qa_soak.cpp`, `DatabaseWorker` (`releaseMemory`/`closeDatabase`), and `SpellChecker::unloadDictionary`, and record before/after deltas in `PERF_BASELINE.md`.
- [x] **M5.4b:** Optimize editor & image hot paths (`NoteEditor::m_lastNormalizedImage` `~8.3 MB` transient retention, `ImagePipeline::needsWhiteBackground` scanline pass, `NoteDocument` load/zoom layout passes and `QCache` byte costing), re-run full `profile_memory.sh` + `profile_perf.sh`, and finalize the `Baseline vs. Post-M5.4` table in `PERF_BASELINE.md`.
- [x] **M5.5:** Milestone M5 review (file-size audit `wc -l`, full `debug-asan` + `release` test verification, manual user validation of RSS/responsiveness, and explicit user confirmation before tagging `v0.5.0-beta.1`).

## M6 — Native Arch Distribution & Release (`v1.0.0`)
> **Scope decision:** Portable packaging (`M6.3` and portable runtime hooks) is deferred to post-`v1.0.0` (e.g., `v1.1.0`) per `docs/living/adr/0008-defer-portable-packaging.md`. Technical notes are preserved in `docs/working/archive/M6_PORTABLE_HANDOFF.md`.
- [x] **M6.1a:** Implement `AppPaths` and `AppConfig` (`src/app/AppPaths.{h,cpp}`, `src/app/AppConfig.{h,cpp}`) strictly for native Linux XDG / `QStandardPaths` resolution (`settings.ini` via `QSettings::IniFormat`, default vaults dir, backups dir) and unit tests in `QTemporaryDir`.
- [x] **M6.1b:** Wire native `AppPaths` and `AppConfig` across `main.cpp`, `BackupService`, `SpellChecker` (system Hunspell lookup), and `MainWindow` (migrating/keeping existing `QSettings` keys compatible) with offscreen tests.
- [x] **M6.2:** Implement native Arch Linux packaging: CMake `install()` rules (binary, `.desktop` file, icons, license) and Arch `PKGBUILD` with system dependencies including Noto fonts (`FR-14` / `ADR 0006`) and optional Hunspell dictionaries, validated via a clean native build/install (`cmake --preset release`, `ctest`, `makepkg`).
- [x] **M6.4:** Final native requirements review against `SPEC.md`, update `README.md` for `v1.0.0` native Arch Linux build/install/packaging/usage, and run final native release smoke check (startup time, idle RSS, `radeontop` VRAM if available, and `strace` zero-network verification per `FR-23`).
- [x] **M6.5:** Milestone M6 review (final manual user validation on the native Arch build/package, and explicit user confirmation before tagging `v1.0.0`).

## M7 — Native Windows x64 Port (`v1.1.0-win`)
> **Architecture decision:** See `docs/living/adr/0011-windows-port-toolchain-and-platform-layer.md` (MSVC 2022 + Qt 6 + `vcpkg`, dual distribution via Portable ZIP + Inno Setup per-user installer, bundled Noto fonts and base `en_US`/`pt_BR` dictionaries; validated locally on a Windows PC).
- [x] **M7.0:** Document Windows port decision (`ADR 0011`), update `SPEC.md`, and register Milestone `M7`.
- [x] **M7.1:** Make `CMakeLists.txt` and `CMakePresets.json` cross-platform (MSVC 2022 + `vcpkg.json`, `find_package CONFIG` with `PkgConfig` fallback, `WIN32` subsystem, normalized SQLCipher/Hunspell includes).
- [x] **M7.2:** Implement cross-platform `PlatformFs` (`src/utils/PlatformFs.{h,cpp}`: atomic replace, file sync, owner-only permissions/DACL, same-file check, atomic copy), wire into `BackupService`, `DatabaseExporter`, `PdfExporter`, and `DatabaseWorker`, and add Win32 `VirtualLock`/`VirtualUnlock` + heap trim in `SecureBuffer`/`MemoryTuning`.
- [x] **M7.3:** Implement native Windows UX integration (`packaging/windows/` `.ico`, `.rc`, UTF-8/DPI `.manifest`, DWM dark title bar on top-level windows, Windows dictionary paths/encoding in `SpellChecker` and `MainWindow`).
- [x] **M7.4:** Port the 34-test CTest suite to Windows (`tests/ProcessMetrics.h`, `test_smoke`, `test_exporters`, `test_app_paths_config`, `test_memory_tuning`, `test_qa_soak`, `bench_performance`, runtime DLL PATH wiring in `tests/CMakeLists.txt`) + add atomic overwrite coverage.
- [x] **M7.5:** Add Windows packaging (portable `.zip` script via `windeployqt` + bundled Noto fonts & `en_US`/`pt_BR` dictionaries, Inno Setup per-user installer script); GitHub Actions CI (`.github/workflows/ci-windows.yml`) was initially added and later removed in favor of local Windows validation.
- [ ] **M7.6 (Paused — resume on local Windows PC):** Resolve MSVC 2022 compile diagnostics (starting with `src/ui/MainToolbar_Icons.cpp:37` most vexing parse), pass `34/34` sequential CTest on Windows, verify Portable ZIP + Inno Setup installer locally, and perform manual Windows 10/11 GUI validation.

## Deferred / Post-v1.0 (`v1.1.0+`)
- [ ] **M6.3 (Deferred):** Self-contained portable release (`scripts/package_portable.sh`, `$ORIGIN/lib` RPATH, `qt.conf`, bundled Qt 6 libraries/plugins for Wayland/XCB/`imageformats`/`iconengines`, native deps, adjacent `fonts/` with Noto `.ttf` + `OFL.txt`, bundled Hunspell dictionaries, `portable.flag` detection, adjacent local `settings.ini`, isolated `ldd` validation, and portable smoke tests). See `docs/living/adr/0008-defer-portable-packaging.md` and `docs/working/archive/M6_PORTABLE_HANDOFF.md`.

## Product & UX Enhancements (Post-v1.0, Cross-Platform Linux & Windows)
- [x] **UX-01:** Click past end of line in `NoteEditor` places caret at the end of that line (supports Shift+click).
- [x] **UX-02:** Persistable default paste mode in Settings (`FR-15`): `Plain text (default)`, `Rich text (with images)` (sanitized + offline `data:image/` & local file import), and `Ask each time`.
- [x] **UX-03:** Redesign `SettingsDialog` with a left vertical navigation rail dividing settings into `Security`, `Editor`, `Spell Check`, and `Storage & Backups` sections (`FR-03`).
- [x] **UX-04:** Sidebar tree node Copy, Cut, and Paste (`Ctrl+C`, `Ctrl+X`, `Ctrl+V`, context menu, dimmed cut visual state, deep subtree copy via `DatabaseRepository::copySubtree`, cycle-safe cut-move) (`FR-11`).

## Product & UX Backlog TODOs
> Deferred to post-`v1.0.0` per `docs/living/adr/0009-defer-welcome-content-and-quick-guide.md`.
- [ ] Review default welcome note text (`src/app/WelcomeContent.cpp`) and decide which default starter nodes should appear on a fresh vault.
- [ ] Evaluate bundling an optional quick-guide `.db` save inside the program folder explaining how to use the app.
> External note importers (non-binding backlog TODO; architecture locked in `docs/living/adr/0013-external-importers-native-cpp.md`, `FR-30`, `NFR-23`).
- [ ] Add standalone decoupled converter scripts in `scripts/` as reference/utility tools as needed (CherryTree `.ctb` already done in `scripts/convert_cherry_tree_ctb_to_simple_text_editor_db.py`; next candidates: Obsidian/Markdown folder, Joplin `.jex`, Evernote `.enex`, optionally Notion `.zip`).
- [ ] Implement native C++20 importer framework under `src/services/importers/` (shared `IImporter` / `ImporterRegistry` contract, streaming writer reusing `ImagePipeline`, `DatabaseRepository`, `HtmlSanitizer`, and `PlatformFs` atomic `.tmp` + `rename`, plus synthetic test fixtures).
- [ ] Implement native C++20 importers for prioritized formats (Tier 1: CherryTree `.ctb`, Obsidian/Markdown folder, Joplin `.jex`, Evernote `.enex`; Tier 2: Notion `.zip`) and remove/keep Python scripts strictly decoupled from CMake.
- [ ] Add *File → Import...* GUI dialog (`ImportDialog`) with format selection, destination/encryption options, async progress + cancel, and final conversion summary report.
