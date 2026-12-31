# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M6.2`
- **Title:** Implement native Arch Linux packaging (CMake `install()`, `.desktop`, SVG icon, `PKGBUILD`)

> **Scope note (ADR 0008):** Packaging is strictly native Arch Linux (`v1.0.0`). Do NOT bundle Qt 6 libraries/plugins, fonts, or dictionaries, and do NOT modify `STE_PORTABLE_BUILD` or `portable` preset.

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `LICENSE`, `CMakePresets.json`
- **Header only (API contract — do NOT read `.cpp`):** None
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `CMakeLists.txt` (`project(`, `add_executable(simple-text-editor`, `STE_PORTABLE_BUILD`, end of file), `docs/living/SPEC.md` (`FR-14`, `FR-23`, `NFR-03`), `docs/living/adr/0006-curated-noto-fonts-external-loading.md`, `docs/living/adr/0008-defer-portable-packaging.md`

## Scope and Deliverables
1. **CMake version and `install()` rules (`CMakeLists.txt`):**
   - Bump `project(simple-text-editor VERSION ...)` from `0.0.1` to `1.0.0`.
   - Use `include(GNUInstallDirs)` and add native install rules for:
     - Binary `simple-text-editor` -> `${CMAKE_INSTALL_BINDIR}`
     - Desktop entry `packaging/simple-text-editor.desktop` -> `${CMAKE_INSTALL_DATADIR}/applications`
     - Scalable SVG icon `packaging/simple-text-editor.svg` -> `${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps`
     - License `LICENSE` -> `${CMAKE_INSTALL_DATADIR}/licenses/simple-text-editor`
2. **Desktop metadata and minimalist SVG icon:**
   - Create `packaging/simple-text-editor.desktop` (standard FreeDesktop entry: `Name`, `Comment`, `Exec=simple-text-editor`, `Icon=simple-text-editor`, `Categories=Office;TextEditor;`, `Terminal=false`).
   - Create `packaging/simple-text-editor.svg` (clean, minimalist monochrome/dark vector icon matching the `#000000` aesthetic).
3. **Arch Linux `PKGBUILD` (`packaging/arch/PKGBUILD`):**
   - Package metadata: `pkgname=simple-text-editor`, `pkgver=1.0.0`, `pkgrel=1`, `arch=('x86_64')`, `license=('MIT')`, offline-safe local-source layout (or standard `PKGBUILD` ready for Arch).
   - Runtime `depends`: `qt6-base`, `qt6-svg`, `sqlcipher`, `openssl`, `libwebp`, `hunspell`, `noto-fonts` (per `FR-14` / `ADR 0006`).
   - `makedepends`: `cmake`, `ninja`, `pkgconf` (and `qt6-tools` only if actually required).
   - `optdepends`: Hunspell dictionary packages (e.g., `hunspell-en_us`, `hunspell-pt_br` / AUR hint).
   - `build()`, `check()`, and `package()` invoking CMake with `Release`, `DESTDIR="$pkgdir"`, and `ctest --output-on-failure` (`QT_QPA_PLATFORM=offscreen`).
4. **Verification:**
   - Run `cmake --preset release`, `cmake --build --preset release`, and `ctest --preset release --output-on-failure`.
   - Validate staged install via `cmake --install build/release --prefix <temp_dir>/usr` and verify all 4 installed paths (binary, `.desktop`, `.svg`, `LICENSE`).
   - Validate `packaging/arch/PKGBUILD` syntax (`bash -n packaging/arch/PKGBUILD` and `namcap` if installed, or `makepkg --printsrcinfo` / local `makepkg` if possible without network/sudo).

## Files Allowed to Create/Edit
- `CMakeLists.txt`
- `packaging/simple-text-editor.desktop`
- `packaging/simple-text-editor.svg`
- `packaging/arch/PKGBUILD`

## Acceptance Criteria (Definition of Done)
- [ ] `CMakeLists.txt` reports `VERSION 1.0.0` and installs binary, `.desktop`, SVG icon, and `LICENSE` under standard `GNUInstallDirs` paths.
- [ ] `packaging/simple-text-editor.desktop` and `packaging/simple-text-editor.svg` exist and pass syntax/sanity checks (`desktop-file-validate` if installed).
- [ ] `packaging/arch/PKGBUILD` declares MIT license, required system deps including `noto-fonts`, and optional Hunspell dictionaries, with clean `build()`/`check()`/`package()`.
- [ ] `release` preset builds with 0 errors and 0 warnings; all `ctest --preset release` tests pass; staged `cmake --install` contains expected files.
- [ ] `debug` preset build/tests stay green if any CMake logic affects both configs.
