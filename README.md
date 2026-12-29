# Simple Text Editor

An ultra-lightweight, 100% offline, locally encrypted hierarchical rich text editor built with **C++20** and **Qt 6 Widgets** for Arch Linux (native and portable builds).

> **Status:** Early development (`v0.0.1` — Milestone 0 setup).

## Features

- **Minimalist dark UI:** Fixed pure-black (`#000000`) interface with a single toolbar, hamburger menu, sidebar tree, and automatic heading index.
- **Hierarchical notes:** Multi-level N-ary tree with drag-and-drop, context actions, and a trash bin with configurable retention.
- **Encrypted local storage:** Single-file SQLCipher 4.x database (4 KB page-level AES-256-CBC + HMAC-SHA512) with WAL mode, auto-save, and atomic backups.
- **Fast search & media:** SQLite FTS5 full-text search, adaptive `libwebp` image pipeline with viewport lazy loading, and on-demand `libhunspell` spell checking.
- **Offline & portable:** Zero network calls or telemetry; runs natively on Arch Linux or self-contained via a `portable.flag` marker.

## Tech Stack

- **Language & UI:** C++20, Qt 6 Widgets (CPU-first raster rendering)
- **Build & Test:** CMake >= 3.25, Ninja, CTest / QtTest
- **Libraries:** SQLCipher 4.x, OpenSSL 3.x+ (`libcrypto`), `libwebp`, `libhunspell` *(optional: `libzip`)*

## Prerequisites (Arch Linux)

```bash
sudo pacman -S qt6-base qt6-svg cmake ninja sqlcipher openssl libwebp hunspell
```

## Build and Test

```bash
# Configure and build (Debug)
cmake --preset debug
cmake --build --preset debug

# Run unit tests
ctest --preset debug --output-on-failure
```

### Available Presets

| Preset | Description |
| :--- | :--- |
| `debug` | Debug build with unit tests enabled |
| `debug-asan` | Debug build with AddressSanitizer and UndefinedBehaviorSanitizer |
| `release` | Release build (`-O3` + LTO) with unit tests |
| `portable` | Release build (`-O3` + LTO) with `$ORIGIN/lib` RPATH |

## Project Layout

```text
src/
├── app/          # Bootstrap, portable mode, config, single-instance lock
├── ui/           # MainWindow, toolbar, sidebar, editor, dialogs
├── models/       # N-ary tree model and heading index
├── services/     # Image pipeline, LRU cache, spell checker, exporters
├── persistence/  # RAII SQLCipher wrapper, worker thread, backups
└── utils/        # SecureBuffer, HTML sanitizer, shared types
docs/
├── living/       # Spec, architecture, data model, conventions, ADRs
└── working/      # Roadmap, active task, session handoff
tests/            # Unit tests (CTest / QtTest)
scripts/          # Portable packaging and helper scripts
```

## Documentation

- [Specification](docs/living/SPEC.md) — Functional and non-functional requirements
- [Architecture](docs/living/ARCHITECTURE.md) — Layers, threading model, and class contracts
- [Data Model](docs/living/DATA_MODEL.md) — SQLCipher schema, PRAGMAs, FTS5, cache, and backups
- [Conventions](docs/living/CONVENTIONS.md) — English-only policy, C++20/Qt6 style, Git commits, and SemVer
- [Roadmap](docs/working/ROADMAP.md) — Milestones from M0 to `v1.0.0`
