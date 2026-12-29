# AGENTS.md — Operational Instructions for AI Agents

## 1. Identity and Stack
* **Project:** Ultra-lightweight, 100% offline, locally encrypted hierarchical rich text editor (native Arch Linux + portable mode).
* **Required stack:** C++20, Qt 6 (**strictly Qt Widgets**, CPU-first raster engine), CMake + Ninja, SQLCipher 4.x (native C API + OpenSSL 3.x or higher), `libwebp` (native C API), `libhunspell`.
* **Root namespace:** `ste`.
* **Language:** **English only** for all code, identifiers, comments, commits, configs, and repository docs (see `docs/living/CONVENTIONS.md`).

## 2. Strict Context Economy Rule (Mandatory)
* **NEVER** read all files in `docs/living/` or explore the entire repository by default.
* At the start of any session (especially after `/clear`), read **only**:
  1. `AGENTS.md` (this file)
  2. `docs/working/HANDOFF.md`
  3. `docs/working/CURRENT_TASK.md`
* Read files in `docs/living/` or `src/` **only** if they are explicitly listed in the `Allowed Reading` section of `CURRENT_TASK.md`.
* To look up a specific FR/NFR in `docs/living/SPEC.md`, search only for the requested ID (`FR-X` or `NFR-X`) instead of loading the entire file.

## 3. Canonical Commands
```bash
# Configure (Debug)
cmake --preset debug

# Build
cmake --build --preset debug

# Run tests
ctest --preset debug --output-on-failure

# Format changed files
clang-format -i <files>
```

## 4. Invariants ("Never Do")
* **NEVER** use `QtSql`, `QVariant` for database BLOBs, Qt Quick/QML, Qt WebEngine, or OpenCV.
* **NEVER** add network calls, telemetry, or external resource loading (`loadResource` accepts only `db://img/...`).
* **NEVER** block the UI Thread with SQLCipher, WebP compression/decoding, backups, or heavy exports.
* **NEVER** modify files outside the scope listed in `docs/working/CURRENT_TASK.md`.
* **NEVER** run `git commit` automatically without human review and approval.
* **2-attempt rule:** if a compile/linker error (CMake, `AUTOMOC`, symbols) persists after 2 attempts, **stop immediately**, document the exact error in `docs/working/HANDOFF.md`, and request human intervention.

## 5. Session Protocol
1. Read `AGENTS.md`, `HANDOFF.md`, and `CURRENT_TASK.md`.
2. Read only the files listed under `Allowed Reading`.
3. Implement strictly the scope of the active task following `docs/living/CONVENTIONS.md`.
4. Run `cmake --build --preset debug` and `ctest --preset debug --output-on-failure`.
5. Update `docs/working/HANDOFF.md` (overwrite keeping **<= 25 lines**) and check off completed items in `docs/working/ROADMAP.md`.
6. Report a short summary + `git status` + suggested git commit per `docs/living/CONVENTIONS.md` and wait for human review before committing and running `/clear`.

## 6. Pointer Index (`docs/living/`) — Consult On Demand Only
| Topic | File |
| :--- | :--- |
| Functional and non-functional requirements (FR/NFR) | `docs/living/SPEC.md` |
| Layers, threading, flows, and `.h` signatures | `docs/living/ARCHITECTURE.md` |
| SQLCipher schema, PRAGMAs, FTS5, cache, and backups | `docs/living/DATA_MODEL.md` |
| C++20/Qt6 style, English-only policy, Conventional Commits, SemVer | `docs/living/CONVENTIONS.md` |
| Locked-in decisions (Qt6, SQLCipher, libwebp, etc.) | `docs/living/adr/0001..000X-*.md` |
