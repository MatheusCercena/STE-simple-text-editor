# CURRENT_TASK — Active Task

## Task ID
* **`M7.6`** — Finish Windows MSVC 2022 compile polish, run `34/34` Windows CTest suite, and validate Portable ZIP + Inno Setup Installer (paused until resuming on a local Windows PC).

## Context & Current State
All cross-platform infrastructure (`M7.0`–`M7.5`, see `docs/living/adr/0011-windows-port-toolchain-and-platform-layer.md`) is already implemented, verified on Arch Linux (`34/34` in `debug` and `debug-asan`), and pushed to `main` (`27309cd`).

On GitHub Actions (`windows-latest`), **Qt 6.8.3 install**, **vcpkg manifest dependencies (`openssl`, `sqlcipher`, `libwebp`, `hunspell`)**, and **CMake `win-release` configure** all succeeded. Compilation stopped at `[15/190]` on an MSVC-specific parse error in `src/ui/MainToolbar_Icons.cpp`.

## Known First Compile Error to Fix
* **File:** `src/ui/MainToolbar_Icons.cpp` (lines 36–42)
* **Code:** `QPen pen(QColor(Qt::white));`
* **MSVC error (line 41):** `cannot convert argument 1 from 'QPen (__cdecl *)(QColor)' to 'const QPen &'` (most vexing parse under MSVC `/permissive-`).
* **Fix:** Replace with brace initialization `QPen pen{QColor(Qt::white)};` and scan/fix any remaining MSVC `/W4 /permissive-` compile or link diagnostics across the remaining ~175 build targets.

## Local Windows PC Resume Checklist
1. **Prerequisites (Windows 10 1903+ / Windows 11 x64):**
   * Visual Studio 2022 (workload *Desktop development with C++*, including MSVC v143 + Windows SDK + CMake/Ninja).
   * Qt 6.8.x (`msvc2022_64` desktop kit, e.g. `C:\Qt\6.8.3\msvc2022_64`).
   * `vcpkg` cloned & bootstrapped (set `VCPKG_ROOT=C:\vcpkg`).
   * Inno Setup 6 (`ISCC.exe`) for building the per-user Windows installer.
2. **Open "x64 Native Tools Command Prompt for VS 2022" (or PowerShell with `vcvars64`):**
   ```powershell
   $env:VCPKG_ROOT = "C:\vcpkg"
   cmake --preset win-release -DCMAKE_PREFIX_PATH="C:\Qt\6.8.3\msvc2022_64"
   cmake --build --preset win-release
   ```
3. **Fix any remaining MSVC compile/link errors** (starting with `src/ui/MainToolbar_Icons.cpp:37`), keeping Arch Linux GCC/Clang compatibility intact.
4. **Run full sequential Windows test suite (`34/34`):**
   ```powershell
   ctest --preset win-release --output-on-failure
   ```
5. **Package both Windows distributions locally:**
   ```powershell
   .\packaging\windows\package_windows.ps1 `
     -BuildDir "build/win-release" `
     -OutDir "dist/windows" `
     -Version "1.0.0" `
     -QtBinDir "C:\Qt\6.8.3\msvc2022_64\bin" `
     -FontsDir "<path-to-noto-fonts>" `
     -DictionariesDir "<path-to-en_US-pt_BR-dicts>"

   & "C:\Program Files (x86)\Inno Setup 6\ISCC.exe" `
     "/DAppVersion=1.0.0" `
     "/DStageDir=$((Resolve-Path dist/windows/simple-text-editor-1.0.0-win64-portable).Path)" `
     "/DOutDir=$((Resolve-Path dist/windows).Path)" `
     "packaging/windows/installer.iss"
   ```
6. **Manual Windows GUI verification:**
   * Launch `simple-text-editor.exe` outside a terminal (verify no `cmd.exe` console window).
   * Verify DWM dark title bar, `#000000` palette, bundled Noto fonts, HiDPI scaling.
   * Create/open vault in a path containing spaces & accents, test WebP image insert, spell-check (`en_US`/`pt_BR`), PDF export & DB export overwrite, backup rotation (`.bak1.db`/`.bak2.db`), `SingleInstanceLock`, and 0 network connections.
7. **Re-verify Arch Linux (`debug` + `debug-asan` 34/34), commit, push, and confirm `.github/workflows/ci-windows.yml` passes green to produce release artifacts.**

## Allowed Reading (When Resuming)
* `docs/living/adr/0011-windows-port-toolchain-and-platform-layer.md`
* `CMakeLists.txt`, `CMakePresets.json`, `tests/CMakeLists.txt`, `vcpkg.json`
* `src/ui/MainToolbar_Icons.cpp` (and any file flagged by MSVC during `cmake --build --preset win-release`)
* `packaging/windows/package_windows.ps1`, `packaging/windows/installer.iss`, `.github/workflows/ci-windows.yml`
