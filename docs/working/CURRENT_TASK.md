# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M6.1a`
- **Title:** Implement `AppPaths` and `AppConfig` (`portable.flag` detection, local INI vs. XDG paths, and unit tests)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/utils/Types.h`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/FontRegistry.h`, `src/services/SpellChecker.h`, `src/persistence/BackupService.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-29`, `NFR-03`, `FR-14`, `FR-26`), `docs/living/adr/0006-curated-noto-fonts-external-loading.md`, `CMakeLists.txt` (`STE_APP_SOURCES`), `tests/CMakeLists.txt` (test registration block)

## Scope and Deliverables
1. **Implement `src/app/AppPaths.{h,cpp}` (`ste::AppPaths`):**
   - Resolve mode strictly from `<baseDir>/portable.flag` (defaulting `baseDir` to `QCoreApplication::applicationDirPath()`, with an explicit `resolve(const QString& appDir)` overload for deterministic unit testing).
   - Provide clean, documented path getters for both **Portable** and **Installed (XDG)** modes (`FR-29`, `NFR-03`):
     - `isPortable()`, `appDir()`, `configFilePath()` (INI file: `<appDir>/settings.ini` in portable mode; `QStandardPaths::AppConfigLocation` + `/settings.ini` in XDG mode).
     - `defaultVaultsDir()` (`<appDir>/vaults` vs. `QStandardPaths::AppDataLocation` + `/vaults`).
     - `backupsDir()` (`<appDir>/backups` vs. `QStandardPaths::AppDataLocation` + `/backups`).
     - `fontsDir()` (`<appDir>/fonts` in portable mode; also expose adjacent fonts check path for `ADR 0006` external loading).
     - `dictionariesDir()` (`<appDir>/dictionaries` in portable mode; empty or system path fallback documented clearly for `M6.1b` `SpellChecker` wiring).
   - Provide a helper `ensureUserDirs()` that creates writable app dirs without throwing (returns `bool` or `Result<void>`).
2. **Implement `src/app/AppConfig.{h,cpp}` (`ste::AppConfig`):**
   - Wrap `QSettings(paths.configFilePath(), QSettings::IniFormat)` (avoiding registry/platform dconf backends so both portable and installed modes stay predictable and file-backed).
   - Expose typed getters/setters matching existing app settings needs (without hardcoding unrequested product defaults): `lastVaultPath()`, `spellCheckLanguage()`, `spellCheckEnabled()`, `pasteRichPrompt()`, `backupCount()`, `trashRetentionDays()`, `toolbarPinned()`, `sync()`.
   - Provide an injectable/path-based constructor so unit tests operate in isolated `QTemporaryDir`s without touching user XDG directories.
3. **Register & test:**
   - Add `src/app/AppPaths.cpp` and `src/app/AppConfig.cpp` to `STE_APP_SOURCES` in `CMakeLists.txt`.
   - Add `tests/test_app_paths_config.cpp` registered in `tests/CMakeLists.txt` testing:
     - Portable detection when `portable.flag` exists vs. XDG fallback when absent.
     - Exact path resolution for config, vaults, backups, fonts, and dictionaries in both modes.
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
- [ ] `ste::AppPaths` accurately detects `portable.flag` and separates portable root paths from Linux XDG paths (`FR-29`, `NFR-03`).
- [ ] `ste::AppConfig` persists strictly via `QSettings::IniFormat` to the resolved `configFilePath()` and supports isolated temp-dir testing.
- [ ] `test_app_paths_config` covers portable mode, XDG mode, directory creation, and INI round-trip persistence with zero side effects on user home directories.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
