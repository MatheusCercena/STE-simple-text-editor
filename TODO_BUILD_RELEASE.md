# Build & Release Optimization Backlog (`TODO_BUILD_RELEASE.md`)

Deferred build, link, and packaging optimizations to evaluate **only during the final release / hardening phase**, after core feature work is complete. None of these are enabled in day-to-day `debug` presets to keep dev builds fast, debuggable, and low-RAM.

## 1. Link-Time Optimization (LTO / ThinLTO)
- **Current state:** `STE_ENABLE_LTO=ON` is already wired in `CMakeLists.txt` and enabled in the `release` and `portable` presets via `INTERPROCEDURAL_OPTIMIZATION`.
- **Deferred work:**
  - Verify GCC LTO (`-flto=auto`) vs. Clang ThinLTO (`-flto=thin`) binary size, startup latency, and RAM footprint on the final codebase.
  - Ensure `STE_USE_FAST_LINKER` remains disabled or explicitly validated with the chosen LTO toolchain (`lld` for Clang ThinLTO, `ld.bfd`/`ld.gold` LTO plugin for GCC).
  - Measure peak RAM during final LTO link on 8 GiB machines and document minimum build RAM requirements.

## 2. Profile-Guided Optimization (PGO) — Optional
- **Scope:** Evaluate only if startup latency (`NFR-1`) or note-switching / FTS5 / HTML rendering latency needs extra headroom in release builds.
- **Deferred work:**
  - Add an isolated `release-pgo-gen` / `release-pgo-use` workflow (never part of default presets).
  - Define a reproducible offline profiling workload (vault open, tree load, note switch, WebP decode, FTS5 search, PDF export).

## 3. Isolated Unity Build Preset (CI / Release Only)
- **Rule:** Do **not** enable `CMAKE_UNITY_BUILD` in `debug` or `debug-asan` presets (increases per-TU RAM spikes and hurts single-file incremental edit latency).
- **Deferred work:**
  - Test an isolated `release-unity` or CI-only preset (`-DCMAKE_UNITY_BUILD=ON -DCMAKE_UNITY_BUILD_BATCH_SIZE=8`) to accelerate clean CI/release builds once code stabilizes.
  - Fix any anonymous-namespace or static-symbol collisions surfaced by Unity Build before adopting it in CI.

## 4. Debug Info & Dev-Link Ergonomics (Optional Future Tuning)
- **Split DWARF (`-gsplit-dwarf`) / DWARF-5:** Evaluate in `debug` if `libste_core.a` (currently ~45 MiB) and test binaries grow significantly as more modules are added.
- **Shared `ste_core` for Debug-only test builds:** If test count grows beyond ~50 targets and incremental link time becomes a bottleneck again even with `mold`/`lld`, evaluate an opt-in `BUILD_SHARED_LIBS` mode for `ste_core` in `debug` only (keeping `STATIC` for `release`/`portable`).

## 5. Binary Size, Stripping & Portable Packaging
- Verify symbol stripping (`strip --strip-unneeded` or separate `.debug` symbols) for `release` and `portable` artifacts.
- Validate `$ORIGIN/lib` RPATH resolution (`ldd` / `readelf -d`) and bundle only required Qt 6 Widgets plugins (`platforms`, `imageformats`, `iconengines`) + SQLCipher / OpenSSL / libwebp / hunspell shared libraries for portable mode.
- Add reproducible Arch Linux `PKGBUILD` / release tarball packaging checks and CI build-cache configuration (`ccache` / `sccache`).
