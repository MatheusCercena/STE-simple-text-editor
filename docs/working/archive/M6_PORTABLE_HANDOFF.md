# M6 Portable Mode — Technical Handoff (Deferred to Post-`v1.0.0`)

* **Status:** Deferred (`v1.1.0` or later)
* **Decision reference:** `docs/living/adr/0008-defer-portable-packaging.md`
* **Preserved from:** `docs/working/ROADMAP.md` (`M6.1a`, `M6.1b`, `M6.3`, `M6.4`, `M6.5`), `docs/working/CURRENT_TASK.md` (pre-refactor `M6.1a` draft), `docs/living/SPEC.md` (`FR-14`, `FR-29`, `NFR-03`, `NFR-20`), and immutable ADRs `0002`, `0003`, `0006`.

> **Purpose:** Preserve all technical requirements, directory layouts, runtime hooks, and verification steps for the self-contained portable release so `v1.1.0` can resume without rediscovering prior design decisions. Do **not** implement these items during `v1.0.0`.

---

## 1. Existing Dormant Hooks Already in Repository

Before deferring portable packaging, the following hooks were already present in the codebase and remain harmless when unused:

| Location | Current State | Notes for `v1.1.0` |
| :--- | :--- | :--- |
| `CMakeLists.txt` | `option(STE_PORTABLE_BUILD ... OFF)`, `BUILD_RPATH` / `INSTALL_RPATH "$ORIGIN/lib"`, `INSTALL_RPATH_USE_LINK_PATH FALSE` | Keep default `OFF` for native builds; enable via the `portable` preset when packaging. |
| `CMakePresets.json` | `portable` configure & build presets (`Release`, `-O3`, `LTO`, `STE_PORTABLE_BUILD=ON`, `STE_BUILD_TESTS=OFF`) | Ready as a starting point; verify against the `v1.0.0` `install()` layout before shipping. |
| `src/utils/FontRegistry.h` | Checks `<applicationDirPath>/fonts/` once at startup and loads `.ttf`/`.otf` via `QFontDatabase::addApplicationFont()` | Already aligns with ADR 0006; portable bundle only needs to populate `fonts/` + `OFL.txt`. |
| `src/services/SpellChecker.h` | `discoverSystemDictionaries(extraSearchDirs)` & `loadDefaultDictionary(extraSearchDirs)` | Supports injecting `<appDir>/dictionaries` once portable mode is active. |
| `src/ui/MainWindow.cpp` (`~L399-L403`) | Missing-dictionary message box currently mentions portable mode and `<appDir>/dictionaries` | Align text with `v1.0.0` native mode or restore/refine when portable mode ships. |

---

## 2. Deferred Runtime Design (`AppPaths` / `AppConfig` — from original `M6.1a` / `M6.1b`)

When resuming `FR-29` / `NFR-03` post-`v1.0.0`, extend the native XDG `AppPaths` implementation with:

* **Mode detection:** Check for `<baseDir>/portable.flag` (where `baseDir` defaults to `QCoreApplication::applicationDirPath()`, with a `resolve(const QString& appDir)` overload for deterministic unit testing in `QTemporaryDir`).
* **Portable path mapping (when `portable.flag` exists):**
  * `configFilePath()` -> `<appDir>/settings.ini` (`QSettings::IniFormat`)
  * `defaultVaultsDir()` -> `<appDir>/vaults`
  * `backupsDir()` -> `<appDir>/backups`
  * `fontsDir()` -> `<appDir>/fonts` (optional adjacent `.ttf`/`.otf` + `OFL.txt`, ADR 0006)
  * `dictionariesDir()` -> `<appDir>/dictionaries` (passed as `extraSearchDirs` to `SpellChecker`)
* **Testing requirements:**
  * Portable detection when `portable.flag` is present vs. XDG fallback when absent.
  * Exact path resolution for config, vaults, backups, fonts, and dictionaries in both modes.
  * `AppConfig` INI round-trip persistence, reload, corrupt-key defaults, and zero mutation of `~/.config` or `~/.local`.
* **Runtime wiring:** Pass `paths.fontsDir()` / `paths.dictionariesDir()` / `paths.backupsDir()` across `main.cpp`, `FontRegistry`, `SpellChecker`, `BackupService`, and `MainWindow` with offscreen tests.

---

## 3. Portable Bundle Layout & Packaging Script (`scripts/package_portable.sh` — original `M6.3`)

Target self-contained layout (USB-friendly, relative paths only):

```text
<dist>/
├── simple-text-editor      # Release binary built with STE_PORTABLE_BUILD=ON ($ORIGIN/lib RPATH)
├── portable.flag           # Empty marker file enabling portable mode
├── qt.conf                 # Points Qt to local plugins/ (and lib/ if needed)
├── settings.ini            # Created on first run (never bundled pre-populated with secrets)
├── vaults/                 # Default user vault directory (created on demand)
├── backups/                # Default rotated backup directory (created on demand)
├── lib/                    # Bundled Qt 6 + native shared libraries
├── plugins/
│   ├── platforms/          # Wayland and XCB platform plugins
│   ├── imageformats/       # Needed Qt imageformat plugins
│   └── iconengines/        # SVG icon engine plugin (qsvgicon)
├── fonts/
│   ├── NotoSans-*.ttf
│   ├── NotoSerif-*.ttf
│   ├── NotoSansMono-*.ttf
│   └── OFL.txt             # SIL Open Font License notice (ADR 0006)
└── dictionaries/           # Optional/bundled Hunspell .aff / .dic pairs (+ license notices)
```

### Key Packaging Checklist
1. Build with `cmake --preset portable && cmake --build --preset portable`.
2. Confirm binary `RUNPATH`/`RPATH` resolves strictly to `$ORIGIN/lib` (`readelf -d` / `patchelf --print-rpath`).
3. Generate `qt.conf`:
   ```ini
   [Paths]
   Plugins = plugins
   ```
   (Verify `Prefix` / `Libraries` behavior under target Qt 6 version.)
4. Bundle Qt 6 shared libraries (`Core`, `Gui`, `Widgets`, `PrintSupport`, `Concurrent`, `Svg`, plus platform plugin transitive deps such as Wayland/XCB/DBus/xkbcommon as required).
5. Bundle required Qt plugins: `platforms` (Wayland + XCB), `imageformats`, `iconengines`.
6. Bundle native non-system libraries (per ADR 0002 & ADR 0003): `sqlcipher`, OpenSSL `libcrypto`, `libwebp` (and transitive deps), `libhunspell`. Keep `glibc` / base system ABI libraries unbundled (verify minimum supported distro baseline).
7. Copy curated Noto font files (`Noto Sans`, `Noto Serif`, `Noto Sans Mono`) and `OFL.txt` into `<dist>/fonts/` (never commit `.ttf`/`.otf` files into git or `resources.qrc`, per ADR 0006).
8. Bundle selected Hunspell `.aff` / `.dic` pairs (and their licenses) into `<dist>/dictionaries/`.
9. Create `<dist>/portable.flag`.
10. Copy/include third-party license notices (Qt 6 LGPL, OpenSSL, SQLCipher, libwebp, Hunspell, Noto `OFL.txt`).

---

## 4. Verification Checklist (Deferred from `M6.3` / `M6.4` / `M6.5`)

- [ ] **Dependency isolation (`ldd`):** Run `ldd <dist>/simple-text-editor` and on every plugin under `<dist>/plugins/*/*.so` (with no custom `LD_LIBRARY_PATH`), confirming non-system libraries resolve inside `<dist>/lib` and no missing (`not found`) entries exist.
- [ ] **Relocation test:** Move `<dist>` to a different directory (or USB-like path with spaces) and launch with a clean `HOME` / `XDG_CONFIG_HOME` / `XDG_DATA_HOME`.
- [ ] **State isolation:** Verify `settings.ini`, `vaults/`, and `backups/` are written strictly inside `<dist>/` and nothing is created in `~/.config` or `~/.local`.
- [ ] **Offline & resource checks:** Run `strace` zero-network verification (`FR-23`), startup latency, idle RSS, and `radeontop` VRAM check on the portable bundle.
- [ ] **Fonts & spell check:** Confirm Noto fonts render from `<dist>/fonts/` even without system Noto installed, and Hunspell dictionaries load from `<dist>/dictionaries/`.
- [ ] **Platform smoke test:** Manual launch/edit/image/PDF/backup validation on both X11/XCB and Wayland if bundled.

---

## 5. References
* `docs/living/adr/0008-defer-portable-packaging.md`
* `docs/living/adr/0002-sqlcipher-native-c-api.md`
* `docs/living/adr/0003-libwebp-sharp-yuv.md`
* `docs/living/adr/0006-curated-noto-fonts-external-loading.md`
* `docs/living/SPEC.md` (`FR-14`, `FR-29`, `NFR-03`, `NFR-20`)
