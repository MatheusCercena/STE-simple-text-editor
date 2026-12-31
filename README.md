# Simple Text Editor

An ultra-lightweight, 100% offline, locally encrypted hierarchical rich text editor built with **C++20** and **Qt 6 Widgets** for Arch Linux.

> **Status:** `v1.0.0` native Arch Linux release. Portable self-contained packaging (`FR-29`) is intentionally deferred to post-`v1.0.0` — see [ADR 0008](docs/living/adr/0008-defer-portable-packaging.md).

## Features

- **Minimalist pure-black UI:** Fixed `#000000` dark theme with zero menu bar, a single pinnable toolbar, a hamburger menu, zero cosmetic UI animations, a left sidebar tree, and an automatic heading index.
- **Hierarchical notes:** Multi-level N-ary tree with drag-and-drop reordering/reparenting (with cycle protection), context menu actions, and an internal trash bin with configurable retention (default `30` days).
- **Rich text & safe editing:** Essential formatting, curated Noto typography (`Noto Sans` `11 pt` default, `Noto Serif`, `Noto Sans Mono`, `125%` line height, `50%`–`200%` zoom), plain-text paste by default (with optional sanitized rich-paste prompt), and a curated special character picker.
- **Encrypted local storage:** Single-file SQLCipher 4.x database (4 KB pages, AES-256-CBC + HMAC-SHA512, WAL mode) with optional password protection (4–16 characters), single-instance file locking, 1-minute incremental auto-save, and up to 2 automatic rotating backups on close.
- **Fast search, images, spell check & export:** SQLite FTS5 full-text search, asynchronous adaptive `libwebp` image pipeline with SHA-256 deduplication and viewport lazy loading (capped 15 MB decoded cache), on-demand `libhunspell` spell checking (off by default), PDF export (auto-adjusted for white paper), and consolidated `.db` export.
- **100% offline:** Zero network APIs, telemetry, update checks, or external resource loading (`loadResource` accepts only `db://img/...`).

## Tech Stack

- **Language & UI:** C++20, Qt 6 Widgets (CPU-first raster rendering, `Qt6::Svg`, `Qt6::PrintSupport`, `Qt6::Concurrent`)
- **Build & Test:** CMake >= 3.25, Ninja, CTest / QtTest (`QT_QPA_PLATFORM=offscreen`)
- **Native Libraries:** SQLCipher 4.x, OpenSSL 3.x+ (`libcrypto`), `libwebp`, `libhunspell`
- **Architecture Layers:** `UI` (`Qt Widgets`) → `Models` (`N-ary tree`, `HeadingIndex`) → `Services` (`ImagePipeline`, `NoteCache`, `SpellChecker`, exporters) → `Persistence` (dedicated worker thread, RAII SQLCipher wrapper, online backups)

## Prerequisites (Arch Linux)

```bash
# Runtime dependencies
sudo pacman -S qt6-base qt6-svg sqlcipher openssl libwebp hunspell noto-fonts

# Build dependencies
sudo pacman -S cmake ninja pkgconf

# Optional spell-checking dictionaries
sudo pacman -S hunspell-en_us
# Brazilian Portuguese dictionary is available in AUR: hunspell-pt_br
```

> **Fonts:** Fonts are **not** bundled or embedded in the executable (`ADR 0006`). Native Arch Linux installations depend on `noto-fonts` with automatic DejaVu and generic system fallbacks.

## Build and Test

```bash
# Configure, build, and run tests (Release: -O3 + LTO)
cmake --preset release
cmake --build --preset release
ctest --preset release --output-on-failure

# Debug build and tests
cmake --preset debug
cmake --build --preset debug
ctest --preset debug --output-on-failure
```

### Available Presets

| Preset | Description |
| :--- | :--- |
| `debug` | Debug build with unit tests enabled |
| `debug-asan` | Debug build with AddressSanitizer and UndefinedBehaviorSanitizer (`-O1`) |
| `profile` | RelWithDebInfo (`-O2` + DWARF, no sanitizers) for profiling |
| `release` | Release build (`-O3` + LTO) with unit tests |
| `portable` | Dormant post-`v1.0.0` preset (`$ORIGIN` RPATH; see [ADR 0008](docs/living/adr/0008-defer-portable-packaging.md)) |

## Install & Arch Linux Packaging

### CMake Install

```bash
cmake --preset release
cmake --build --preset release
DESTDIR=/path/to/stage cmake --install build/release
```

With `-DCMAKE_INSTALL_PREFIX=/usr`, installation places:

- `/usr/bin/simple-text-editor`
- `/usr/share/applications/simple-text-editor.desktop`
- `/usr/share/icons/hicolor/scalable/apps/simple-text-editor.svg`
- `/usr/share/licenses/simple-text-editor/LICENSE`

### Offline Arch Linux `PKGBUILD`

`packaging/arch/PKGBUILD` builds locally from the repository without network access, runs the headless CTest suite in `check()`, and produces a native `.pkg.tar.zst` package:

```bash
cd packaging/arch
makepkg -f

# Optional: inspect generated metadata
makepkg --printsrcinfo

# Install the built package
sudo pacman -U simple-text-editor-1.0.0-1-x86_64.pkg.tar.zst
```

## Native XDG Paths (`AppPaths`)

For `v1.0.0`, configuration and data strictly follow Linux XDG directories via `QStandardPaths` (`AppPaths` / `AppConfig`):

| Purpose | Standard Location (`QStandardPaths`) | Default Path |
| :--- | :--- | :--- |
| INI Configuration (`QSettings::IniFormat`) | `AppConfigLocation` | `$XDG_CONFIG_HOME/simple-text-editor/` (`~/.config/simple-text-editor/`) |
| User Data, Default Vaults & Backups | `AppDataLocation` | `$XDG_DATA_HOME/simple-text-editor/` (`~/.local/share/simple-text-editor/`) |
| Spell-Check Dictionaries | System Hunspell | `/usr/share/hunspell/` |

> **Deferred Portable Mode (`FR-29`):** Detection of `portable.flag`, adjacent INI settings, bundled Qt 6 plugins/libraries, adjacent `fonts/`, and bundled dictionaries are **not** included in `v1.0.0`. See [ADR 0008](docs/living/adr/0008-defer-portable-packaging.md) and [M6_PORTABLE_HANDOFF.md](docs/working/archive/M6_PORTABLE_HANDOFF.md).

## Project Layout

```text
src/
├── app/          # Bootstrap, AppPaths/AppConfig (XDG), SessionController, lock
├── ui/           # MainWindow, toolbar, sidebar, NoteEditor, dialogs
├── models/       # NodeTreeModel and HeadingIndex
├── services/     # ImagePipeline, NoteCache, SpellChecker, PDF/.db exporters
├── persistence/  # RAII SqliteConnection, repository, worker thread, backups
└── utils/        # SecureBuffer, HtmlSanitizer, FontRegistry, MemoryTuning
packaging/
├── arch/         # Offline-safe Arch Linux PKGBUILD
├── simple-text-editor.desktop
└── simple-text-editor.svg
tests/            # QtTest unit/integration/soak tests and bench_performance
docs/
├── living/       # Spec, architecture, data model, conventions, ADRs
└── working/      # Roadmap, active task, session handoff
```

## Documentation

- [Specification](docs/living/SPEC.md) — Functional and non-functional requirements (`FR-01`..`FR-29`, `NFR-01`..`NFR-22`)
- [Architecture](docs/living/ARCHITECTURE.md) — Layers, threading model, and class contracts
- [Data Model](docs/living/DATA_MODEL.md) — SQLCipher schema, PRAGMAs, FTS5, cache, and backups
- [Conventions](docs/living/CONVENTIONS.md) — English-only policy, C++20/Qt6 style, Git commits, and SemVer
- [Roadmap](docs/working/ROADMAP.md) — Milestones from M0 to `v1.0.0` (and post-`v1.0.0` portable backlog)
