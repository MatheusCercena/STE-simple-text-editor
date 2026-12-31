# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M6.1b`
- **Title:** Wire native `AppPaths` and `AppConfig` across `main.cpp` and `MainWindow` with offscreen tests

> **Scope note (ADR 0008):** Portable mode (`portable.flag`, adjacent local INI, portable `fonts/`/`dictionaries/`, and `M6.3`) is **deferred to post-`v1.0.0`**. See `docs/living/adr/0008-defer-portable-packaging.md`.

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/app/AppPaths.h`, `src/app/AppConfig.h`, `src/main.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`, `src/ui/MainWindow_Session.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/persistence/BackupService.h`, `src/services/SpellChecker.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`NFR-03`, `FR-14`, `FR-26`), `docs/living/adr/0008-defer-portable-packaging.md`, `tests/test_vault_lifecycle.cpp` (`QSettings` / backup / vault dir assertions), `tests/CMakeLists.txt` (`test_vault_lifecycle`)

## Scope and Deliverables
1. **Bootstrap native paths and config in `src/main.cpp`:**
   - After configuring `QApplication` metadata, call `ste::AppPaths::resolve()` and `ensureUserDirs()` (logging/handling failure cleanly without crashing or throwing).
   - Instantiate `ste::AppConfig` backed by `paths.configFilePath()` (`QSettings::IniFormat`) and pass/inject `AppPaths` and `AppConfig` into `MainWindow` (preserving testability without touching real `~/.config` or `~/.local`).
2. **Wire `AppPaths` and `AppConfig` in `MainWindow` (`MainWindow.h`, `MainWindow.cpp`, `MainWindow_Session.cpp`):**
   - Replace raw `QSettings` usage in `MainWindow_Session.cpp` (`readLastDatabasePath`, `saveLastDatabasePath`, `loadPersistedPreferences`, `setSpellCheckLanguage`, `setTrashRetentionDays`, `setMaxBackups`) with `ste::AppConfig`, keeping exact key compatibility (`vault/lastDatabasePath`, `spell/language`, `storage/maxBackups`, `storage/trashRetentionDays`).
   - Route default vault directory (`paths.defaultVaultsDir()`) and backup directory (`paths.backupsDir()` passed to `BackupService::createAtomicBackup`) through `ste::AppPaths`.
   - Confirm `SpellChecker` uses native system Hunspell dictionary discovery (no portable directory assumption), and update the missing-dictionary dialog text around `MainWindow.cpp:399` to remove the outdated portable-mode reference (`ADR 0008`).
   - Check `AppConfig` default constants (`kDefaultSpellCheckEnabled`, `kDefaultPasteRichPrompt`, `kDefaultToolbarPinned`, `kDefaultTrashRetentionDays`) against `MainWindow`'s actual initial values and align them if needed. Keep edits in `MainWindow_Session.cpp` tightly scoped (file is 1,217 lines).
3. **Verify with offscreen tests:**
   - Add/extend offscreen tests (in `tests/test_vault_lifecycle.cpp` or a focused test) verifying that `MainWindow` reads/writes persisted preferences strictly via injected `AppPaths`/`AppConfig` inside `QTemporaryDir`, routes backups to `paths.backupsDir()`, and never mutates real `~/.config` or `~/.local`.

## Files Allowed to Create/Edit
- `src/main.cpp`
- `src/app/AppConfig.h` *(only if aligning default constants with `MainWindow`)*
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `src/ui/MainWindow_Session.cpp`
- `tests/test_vault_lifecycle.cpp`
- `tests/CMakeLists.txt` *(only if registering a new test target)*

## Acceptance Criteria (Definition of Done)
- [ ] `src/main.cpp` resolves native XDG `AppPaths`, calls `ensureUserDirs()`, and injects `AppPaths`/`AppConfig` (`settings.ini`) into `MainWindow`.
- [ ] No raw `QSettings` calls remain in `MainWindow_Session.cpp`; existing key names remain compatible.
- [ ] Default vault and backup directories route through `AppPaths`; `MainWindow.cpp` missing-dictionary dialog no longer references portable mode.
- [ ] Offscreen tests confirm persistence round-trip and backup path routing in `QTemporaryDir` with zero mutation of user home directories.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
