# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M6.1a`
- **Title:** Implement native XDG `AppPaths` and `AppConfig` (`QStandardPaths`, `QSettings::IniFormat`, and unit tests)

> **Scope note (ADR 0008):** Portable mode (`portable.flag`, adjacent local INI, portable `fonts/`/`dictionaries/`, and `M6.3`) is **deferred to post-`v1.0.0`**. See `docs/living/adr/0008-defer-portable-packaging.md` and `docs/working/archive/M6_PORTABLE_HANDOFF.md`.

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/utils/Types.h`
- **Header only (API contract — do NOT read `.cpp`):** `src/persistence/BackupService.h`, `src/services/SpellChecker.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`NFR-03`, `FR-14`, `FR-26`), `docs/living/adr/0008-defer-portable-packaging.md`, `CMakeLists.txt` (`STE_APP_SOURCES`), `tests/CMakeLists.txt` (test registration block), `src/ui/MainWindow_Session.cpp` (`QSettings` keys)

## Scope and Deliverables
1. **Implement `src/app/AppPaths.{h,cpp}` (`ste::AppPaths`):**
   - Resolve **native Linux XDG / `QStandardPaths`** paths only (`NFR-03`, `ADR 0008`), with an explicit base-directory overload (`resolve(const QString& configBaseDir, const QString& dataBaseDir)` or equivalent) for deterministic unit testing in `QTemporaryDir`.
   - Provide clean, documented path getters:
     - `configDir()` (`QStandardPaths::AppConfigLocation`).
     - `configFilePath()` (`<configDir>/settings.ini`).
     - `dataDir()` (`QStandardPaths::AppDataLocation`).
     - `defaultVaultsDir()` (`<dataDir>/vaults`).
     - `backupsDir()` (`<dataDir>/backups`).
   - Provide a helper `ensureUserDirs()` that creates writable XDG app directories without throwing (returns `bool` or `Result<void>`).
   - Do **not** add `portable.flag` detection, adjacent `<appDir>/settings.ini`, or portable `fonts/`/`dictionaries/` paths in `v1.0.0`.
2. **Implement `src/app/AppConfig.{h,cpp}` (`ste::AppConfig`):**
   - Wrap `QSettings(paths.configFilePath(), QSettings::IniFormat)` (file-backed, deterministic across desktop environments).
   - Expose typed getters/setters aligned with existing application settings (`lastVaultPath` / `vault/lastDatabasePath`, `spellCheckLanguage` / `spell/language`, `spellCheckEnabled`, `pasteRichPrompt`, `maxBackups` / `storage/maxBackups`, `trashRetentionDays` / `storage/trashRetentionDays`, `toolbarPinned`, `sync()`).
   - Check and align exact key names with `src/ui/MainWindow_Session.cpp` (`vault/lastDatabasePath`, `storage/trashRetentionDays`, `storage/maxBackups`, `spell/language`) to avoid silent settings loss during `M6.1b` wiring.
   - Provide an injectable/path-based constructor so unit tests run strictly in isolated `QTemporaryDir`s without touching real `~/.config` or `~/.local`.
3. **Register & test:**
   - Add `src/app/AppPaths.cpp` and `src/app/AppConfig.cpp` to `STE_APP_SOURCES` in `CMakeLists.txt`.
   - Add `tests/test_app_paths_config.cpp` registered in `tests/CMakeLists.txt` testing:
     - Exact native XDG path resolution for config, vaults, and backups (via `QStandardPaths` and overridden temp dirs).
     - `ensureUserDirs()` directory creation and failure safety.
     - `AppConfig` INI round-trip persistence, reload in a new instance, empty/corrupt key defaults, and `sync()` isolation in `QTemporaryDir`.
     - Zero mutation of real `~/.config` or `~/.local` during tests.

## Files Allowed to Create/Edit
- `src/app/AppPaths.h` *(new)*
- `src/app/AppPaths.cpp` *(new)*
- `src/app/AppConfig.h` *(new)*
- `src/app/AppConfig.cpp` *(new)*
- `tests/test_app_paths_config.cpp` *(new)*
- `CMakeLists.txt`
- `tests/CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] `ste::AppPaths` resolves native Linux XDG / `QStandardPaths` directories cleanly with zero `portable.flag` logic (`NFR-03`, `ADR 0008`).
- [ ] `ste::AppConfig` persists strictly via `QSettings::IniFormat` to `configFilePath()`, supports isolated temp-dir testing, and aligns keys with existing `MainWindow_Session.cpp` usage.
- [ ] `test_app_paths_config` covers XDG path resolution, directory creation, and INI round-trip persistence with zero side effects on user home directories.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
