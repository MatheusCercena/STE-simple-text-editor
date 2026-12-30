# AGENTS.md — Operational Instructions for AI Agents
 
## 1. Identity and Stack
* **Project:** Ultra-lightweight, 100% offline, locally encrypted hierarchical rich text editor (native Arch Linux + portable mode).
* **Required stack:** C++20, Qt 6 (**strictly Qt Widgets**, CPU-first raster engine), CMake + Ninja, SQLCipher 4.x (native C API + OpenSSL 3.x or higher), `libwebp` (native C API), `libhunspell`.
* **Root namespace:** `ste`.
* **Language:** **English only** for all code, identifiers, comments, commits, configs, and repository docs (see `docs/living/CONVENTIONS.md`).
 
## 2. Strict Context Economy Rule (Mandatory)
* **NEVER** read all files in `docs/living/` or explore the entire repository by default.
* This file is loaded automatically. At the start of any session (especially after `/clear`), read **only**:
  1. `docs/working/HANDOFF.md`
  2. `docs/working/CURRENT_TASK.md`
* Read files in `docs/living/` or `src/` **only** if they are explicitly listed in the `Allowed Reading` section of `CURRENT_TASK.md`. The only exception is planning the next task, as defined in step 5 of the `run-task` skill.
* To look up a specific FR/NFR in `docs/living/SPEC.md`, search only for the requested ID (`FR-X` or `NFR-X`) instead of loading the entire file.
 
## 3. Canonical Commands
```bash
# Configure (Debug)
cmake --preset debug
 
# Targeted incremental build (during intermediate steps)
cmake --build --preset debug --target <target>
 
# Full build (task completion / before commit)
cmake --build --preset debug
 
# Run tests (always sequential; SQLCipher PBKDF2 can cause timeouts under ctest -j)
ctest --preset debug --output-on-failure
 
# Format changed files
clang-format -i <files>
```

**Incremental Build Rule (Mandatory):**
* During intermediate development steps, prefer `cmake --build --preset debug --target <target>` (e.g., `test_<module>` or `simple-text-editor`) to avoid relinking all 30+ executables on every edit.
* Reserve the full preset build (`cmake --build --preset debug`) and the full sequential test suite (`ctest --preset debug --output-on-failure`) for task closure and before committing.
* Check `ccache -s` when diagnosing build-cache behavior or unexpectedly slow rebuilds.
 
## 4. Invariants ("Never Do")
* **NEVER** use `QtSql`, `QVariant` for database BLOBs, Qt Quick/QML, Qt WebEngine, or OpenCV.
* **NEVER** add network calls, telemetry, or external resource loading (`loadResource` accepts only `db://img/...`).
* **NEVER** block the UI Thread with SQLCipher, WebP compression/decoding, backups, or heavy exports.
* **NEVER** modify files outside the scope listed in `docs/working/CURRENT_TASK.md` (except `docs/working/HANDOFF.md`, `docs/working/ROADMAP.md`, and `docs/working/CURRENT_TASK.md`).
* **NEVER** run `git commit` if the build or tests fail, and **NEVER** run `git push` automatically without explicit user request.
* **2-attempt rule:** if a configure, build, linker (CMake, `AUTOMOC`, symbols), or test failure persists after 2 attempts, **stop immediately**, document the exact error in `docs/working/HANDOFF.md`, and request human intervention.
 
## 5. Session Protocol
Tasks run through `/run-task`. The full procedure lives in `.agents/skills/run-task/SKILL.md` (single source of truth; do not duplicate it here).
 
## 6. Pointer Index (`docs/living/`) — Consult On Demand Only
| Topic | File |
| :--- | :--- |
| Functional and non-functional requirements (FR/NFR) | `docs/living/SPEC.md` |
| Layers, threading, flows, and `.h` signatures | `docs/living/ARCHITECTURE.md` |
| SQLCipher schema, PRAGMAs, FTS5, cache, and backups | `docs/living/DATA_MODEL.md` |
| C++20/Qt6 style, English-only policy, Conventional Commits, SemVer | `docs/living/CONVENTIONS.md` |
| Locked-in decisions (Qt6, SQLCipher, libwebp, etc.) | `docs/living/adr/0001..000X-*.md` |
 
