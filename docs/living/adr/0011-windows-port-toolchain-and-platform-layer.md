# ADR 0011: Windows Port Toolchain, Platform Abstraction, and Distribution

* **Status:** Accepted
* **Date:** 2026-12-31
* **Related decisions:** ADR 0001, ADR 0002, ADR 0003, ADR 0006, ADR 0008

## Context
`v1.0.0` targeted native Arch Linux build and packaging (`PKGBUILD`), relying on system libraries via `pkg-config`, POSIX filesystem syscalls (`open`, `fsync`, `chmod`, `rename`, `stat`), `mlock`/`munlock`, `/usr/share/hunspell`, and Linux `/proc/self/*` telemetry in tests.

A feasibility audit confirmed that >95% of the codebase is already platform-agnostic (C++20 + Qt 6 Widgets with CPU-first `Fusion` style, SQLCipher C API, OpenSSL 3.x, `libwebp`, `libhunspell`, `QStandardPaths`, `QSettings::IniFormat`, `QLockFile`), making a native Windows x64 port low-risk and clean to maintain alongside Arch Linux without sacrificing lightness or introducing third-party wrappers.

## Decision
1. **Primary Windows toolchain:** **MSVC 2022 (`x64`) + CMake + Ninja + prebuilt Qt 6 + `vcpkg` manifest mode** (`vcpkg.json` for `openssl`, `sqlcipher`, `libwebp`, and `hunspell`). `CMakeLists.txt` resolves dependencies via CMake `CONFIG` packages first and falls back to `PkgConfig`, keeping Arch Linux (and MSYS2/MinGW) builds seamless.
2. **Minimum supported Windows version:** Windows 10 1903+ and Windows 11 (x64), enabling native UTF-8 process code page via `packaging/windows/app.manifest` (`activeCodePage=UTF-8`) and Per-Monitor V2 DPI awareness.
3. **Platform filesystem abstraction (`src/utils/PlatformFs.{h,cpp}`):** Consolidate atomic file replacement, file/directory sync, owner-only permission restriction, same-file identity checks, and atomic file copy behind a `QString`-native API:
   * POSIX: `::rename`, `::fsync`, `::chmod(0600)`, `::stat(st_dev, st_ino)`.
   * Windows: `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`, `FlushFileBuffers`, NTFS owner-only DACL via `SetNamedSecurityInfoW`, `GetFileInformationByHandle`, and UTF-16 Win32 APIs (`CreateFileW`).
4. **Memory hygiene (`NFR-16`):** Extend `SecureBuffer` with `VirtualLock`/`VirtualUnlock` on `_WIN32` alongside `OPENSSL_cleanse()`.
5. **Windows UX parity:** Use the `WIN32` GUI subsystem (no background console window), embed multi-resolution `.ico` + `VERSIONINFO` + UTF-8/DPI manifest, apply `DWMWA_USE_IMMERSIVE_DARK_MODE` on top-level windows to match the pure-black theme (`FR-04`), and look up Hunspell dictionaries in `<appDir>/dictionaries` and `<AppDataLocation>/dictionaries`.
6. **Distribution formats:** Ship **both** a self-contained **portable `.zip`** and a per-user **Inno Setup Windows installer** (`%LOCALAPPDATA%\Programs`, no administrator privileges required), bundling Qt 6 runtime DLLs/minimal plugins (`windeployqt`), native dependency DLLs, curated Noto fonts (`fonts/`, per ADR 0006), and base Hunspell dictionaries (`en_US`, `pt_BR`).
7. **Validation (updated 2026-12-31):** Windows builds, CTest (`34/34`), and packaging artifacts are executed locally on a native Windows PC. The former GitHub Actions workflow (`.github/workflows/ci-windows.yml`) was removed so pushes do not trigger remote CI.

## Consequences
* **Positive:** Native Windows 10/11 support with zero regressions on Arch Linux; eliminates POSIX `rename()` overwrite bugs on Windows (`BackupService`, `DatabaseExporter`, `PdfExporter`, `DatabaseWorker`); avoids slow remote runner overhead by validating directly on a local Windows PC.
* **Negative:** Windows packages are larger (~18–35 MB compressed vs. ~479 KB Arch `.pkg.tar.zst`) because Qt 6, OpenSSL, SQLCipher, libwebp, Hunspell, Noto fonts, and dictionaries are bundled; unsigned Windows binaries will trigger SmartScreen warnings on third-party machines until code-signed.
