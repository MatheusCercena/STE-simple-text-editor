# M5 Execution Playbook — Performance, Memory & QA Stress Testing

> **Scope:** Operational execution reference for milestone `M5` (`v0.5.0-beta.1`).
> **Usage rule:** When generating `CURRENT_TASK.md` for subtask `M5.x`, include only `Global Invariants` and section `§M5.x` in `Allowed Reading`. Move this file and `PERF_BASELINE.md` to `docs/working/archive/` after `M5.5` sign-off.

---

## Global Invariants (Apply to All M5 Subtasks)

1. **Never combine sanitizers with profilers:** Never run `heaptrack`, `perf`, or latency benchmarks on an `ASan`/`UBSan` binary. Maintain two separate presets:
   - `debug-asan`: correctness and leak detection (`-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined`).
   - `profile` (or `relwithdebinfo`): realistic measurements (`-O2 -g -fno-omit-frame-pointer`, NO sanitizers, NO `strip`).
2. **Distinguish all 4 memory/performance classes:**
   - True leaks (lost pointers) -> caught by `ASan`/`LSan`.
   - Logical leaks / unbounded growth (caches, Undo stacks, orphan `QObject`s) -> caught by `test_qa_soak` warmup+plateau + `heaptrack`.
   - `glibc` arena retention / fragmentation -> exposed by comparing `heaptrack` peak vs. `/proc/self/smaps_rollup` (`Private_Dirty`) and `VmRSS`.
   - CPU, disk I/O, and VRAM bottlenecks -> caught by microbenchmarks, `perf`, `strace`, `sqlite3_db_status`, and `radeontop`.
3. **Measure before and after every change:** No optimization is merged without reproducible before/after numbers and passing `debug-asan` tests. Discard changes whose measured gain does not justify added complexity.
4. **Portability guard:** Wrap Linux/glibc-specific calls (`malloc_trim`, `mallopt`, `<malloc.h>`) strictly under `#if defined(__GLIBC__)`.

---

## M5.1 — Profiling & Sanitizer Infrastructure

### Deliverables
1. **`CMakePresets.json`:**
   - Verify/configure `debug-asan` (`-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined`).
   - Add/verify `profile` (`RelWithDebInfo` with `-O2 -g -fno-omit-frame-pointer`, no sanitizers, unstripped symbols for DWARF symbol resolution).
2. **External library suppressions (`tests/lsan.supp`, only if needed):**
   - Suppress proven false-positive one-time leaks strictly in external system libraries (e.g., `libfontconfig`, `libdbus`, `libglib`), never in `ste::*` code.
3. **Automated profiling script (`scripts/profile_memory.sh`):**
   - Accepts an optional target test name (default: `test_qa_soak` once added, or an existing test during M5.1 verification).
   - Step 1: Build `debug-asan` and run the target under `QT_QPA_PLATFORM=offscreen` with `LSAN_OPTIONS` (abort immediately on any ASan/LSan/UBSan error).
   - Step 2: Build `profile` preset.
   - Step 3: Run the target under `heaptrack -o /tmp/ste_profile QT_QPA_PLATFORM=offscreen ...`.
   - Step 4: Run `heaptrack_print` (`--print-peaks --print-leaks --print-temporary`, top 15 entries per category) on the generated `.zst`/`.gz` trace and print a clean text summary readable by CLI/agents.
4. **Verification:** Run `scripts/profile_memory.sh` against an existing test (e.g., `test_spell_checker`) and confirm readable `ste::*` symbols in `heaptrack_print` and 0 errors in `debug-asan`.

### Known Limitations to Account For
- `heaptrack` tracks heap allocations (`malloc`/`new`), not direct `mmap()` mappings, GPU buffers, or internal `glibc` arena fragmentation.
- `LSan` does not catch logical leaks freed on shutdown (covered in `M5.2`).

---

## M5.2 — Automated QA Soak Test (`tests/test_qa_soak.cpp`)

### Design Requirements
1. **Execution mode:** `QtTest` executable registered in `tests/CMakeLists.txt` running headless under `QT_QPA_PLATFORM=offscreen` with a temporary encrypted SQLCipher vault (`QTemporaryDir`).
2. **Deterministic randomness:** Use `std::mt19937` seeded via `STE_SOAK_SEED` environment variable (default `42`) so any detected crash or leak is 100% reproducible.
3. **Mixed action catalog (covering all 3 concurrency domains):**
   - Tree CRUD: create sibling/child, rename, move/reparent, duplicate subtree, soft-delete, restore, empty trash.
   - Editing & formatting: insert text (valid + misspelled words), toggle headings H1–H3 (triggering `HeadingIndex`), Undo/Redo cycles.
   - Rapid note switching across >15 nodes to exercise `NoteCache` LRU eviction (10 pages / 15 MB cap) and `NoteDocument` image cache clearing.
   - `SpellChecker`: toggle ON, highlight block, run `suggest()` on misspelled words, apply replacement via `QTextCursor`, toggle OFF and back ON.
   - Search: FTS5 global searches (including accented terms) and local searches.
   - Image pipeline & lazy loading: generate synthetic `QImage`s (small transparent + large 1920x1080 color), insert, resize, scroll `QScrollBar`, switch away to verify decoded bitmap eviction.
   - Light hibernation (`NFR-17`): dispatch `QWindowStateChangeEvent` minimize/restore cycles.
4. **Async synchronization:** Drain `DatabaseWorker`, `QThreadPool`, and `deleteLater()` queues cleanly via `QSignalSpy` + `QCoreApplication::processEvents()` at batch boundaries.
5. **Warmup + Plateau measurement:**
   - Run 2–3 warmup passes executing all action categories to prime one-time Qt/Fontconfig/SQLite caches, then record baseline metrics.
   - Run 50–150 soak iterations, logging `/proc/self/status` (`VmRSS`, `VmHWM`), `/proc/self/smaps_rollup` (`Private_Dirty`), and `QObject` child counts under `MainWindow`/`NoteEditor` at fixed intervals.
6. **Pass/fail assertions:**
   - Fail (`QFAIL`) if net post-warmup `Private_Dirty` / `VmRSS` grows linearly beyond a strict plateau threshold (e.g., > 2–3 MB net drift between iteration 10 and final iteration).
   - Fail if `QObject` child count grows monotonically across completed cycles.
   - Fail on any `operationFailed` / DB integrity error.
   - Must pass cleanly under both `debug-asan` and `scripts/profile_memory.sh`.

### Known Limitations
- `offscreen` does not measure real Wayland/X11 compositor surfaces, full KDE Breeze backing stores, or GPU VRAM (covered in `M5.3` and `M5.5`).

---

## M5.3 — Microbenchmarks & Hardware Profiling (`NFR-22`)

### Deliverables
1. **Automated microbenchmarks (run on `profile` preset):**
   - **10,000+ node encrypted vault:** measure KDF open time, `DatabaseRepository::loadAllActiveNodes()`, `NodeTreeModel::resetFromMetadata()`, and `Private_Dirty` RAM cost.
   - **FTS5 search latency:** rare term, high-match term, and accented/diacritic term (`unicode61 remove_diacritics 2`) over the 10,000+ node vault.
   - **`ImagePipeline`:** encode time + output byte size for (a) small <600px near-lossless, (b) 2560x1440 downscaled lossy (`use_sharp_yuv=1`), (c) transparent dark image (`needsWhiteBackground`), plus `decodeWebP()` latency.
   - **Cold startup time:** launch to visible/ready `MainWindow`.
   - Explicitly document warm vs. cold OS page-cache conditions for each disk benchmark.
2. **CPU hotspot profiling (`perf`):**
   - Run `perf record -F 999 -g --call-graph fp` (or `dwarf` if needed across system Qt frames) on `profile` preset workloads and capture `perf report --stdio --no-children --percent-limit 1`.
   - Flag any heavy Main Thread work (regex recompilation, redundant `QTextDocument` relayouts, avoidable copies).
3. **Disk I/O & SQLite pager profiling:**
   - `strace -f -e trace=write,pwrite64,fsync,fdatasync -c`: verify **0** DB writes/fsyncs during a 2-minute idle window (`NFR-05`), and count writes/fsyncs during a single edited auto-save cycle.
   - Query `sqlite3_db_status(..., SQLITE_DBSTATUS_CACHE_USED, ...)` before and after `releaseMemory()` (minimize hibernation `NFR-17`).
4. **GPU/VRAM validation (`radeontop`):**
   - On a real KDE Plasma session (not `offscreen`), measure delta VRAM/GTT before launch vs. active editing/image scrolling/minimized to confirm minimal raster-only footprint (`NFR-01`).
5. **Baseline report (`docs/working/PERF_BASELINE.md`):**
   - Record commit hash, compiler/flags, hardware summary, and all baseline tables from steps 1–4.

---

## M5.4 — Data-Driven Optimization Pass

### Recorded M5.2 Findings (Actionable Targets for M5.4 — Do Not Alter Production in M5.3)
1. **Multi-thread `glibc` arena retention & dynamic `M_MMAP_THRESHOLD` (`mallopt(M_ARENA_MAX, 2)` + `M_MMAP_THRESHOLD` + quiescent `malloc_trim(0)`):**
   - Production (`src/main.cpp`) currently uses default `glibc` multi-thread arenas (`8 * nproc`, dynamic `M_MMAP_THRESHOLD` up to `32 MB`, no `malloc_trim`).
   - Note on `test_qa_soak`: `tests/test_qa_soak.cpp` does **not** set `MALLOC_ARENA_MAX=2` via CMake/env; its own `main()` calls `::mallopt(M_ARENA_MAX, 2)` and `::mallopt(M_MMAP_THRESHOLD, 256 * 1024)` under `#if defined(__GLIBC__)` (bypassable via `STE_SOAK_UNBOUNDED_ARENAS=1`), takes purely raw checkpoint measurements (no intermediate `malloc_trim`), and runs a single diagnostic `malloc_trim(0)` only after the final raw checkpoint.
   - Measured M5.2 delta: unbounded default `glibc` (`STE_SOAK_UNBOUNDED_ARENAS=1`) showed `51.9–67.7 MB` `Private_Dirty` (`VmHWM = 126.5 MB`), whereas `M_ARENA_MAX=2` + `M_MMAP_THRESHOLD=256 KB` brought quiescent `Private_Dirty` down to `19.7 MB` (`VmHWM = 87.1 MB`) — up to `-48 MB` `Private_Dirty` and `-39.4 MB` peak RSS reduction.
   - M5.4 action: extract `#if defined(__GLIBC__)` `mallopt(M_ARENA_MAX, 2)` (and empirically evaluate `M_MMAP_THRESHOLD`) into a **shared helper** in `ste_core` called by **both** `src/main.cpp` and `tests/test_qa_soak.cpp` (eliminating divergence between test and production), place `malloc_trim(0)` strictly at quiescent points (vault close, dictionary unload, minimize hibernation), and verify before/after against the M5.3 baseline.
2. **`NoteEditor::m_lastNormalizedImage` transient `8.3 MB` retention:**
   - Inserting a `1920x1080` `QImage` leaves ~`8.3 MB` (`1920 * 1080 * 4` bytes) retained in `NoteEditor::m_lastNormalizedImage` until `m_clipboardCacheTimer` fires.
   - M5.4 action: review `NoteEditor`'s normalization/clipboard cache lifecycle, bound its size or release `m_lastNormalizedImage` promptly after submission/downscaling, and measure before/after in `test_qa_soak` and `heaptrack`.

### Closed-Loop Workflow (Repeat Per Target)
1. Pick 1 proven bottleneck from `M5.1`–`M5.3` data.
2. State hypothesis and target metric.
3. Implement minimal, isolated fix.
4. Re-run `scripts/profile_memory.sh` (`debug-asan` + `heaptrack`) and relevant benchmarks.
5. Keep (`perf(<scope>): ...` commit) only if measured gain justifies complexity; otherwise revert.

### Strict Priority Order
1. **Zero `ASan`/`LSan`/`UBSan` errors** (mandatory first).
2. **Eliminate soak-test logical leaks & unbounded Qt state** (e.g., Undo stack bloat, leaked `QMenu`/dialogs, duplicate signal connections, missing cache eviction).
3. **Reduce peak heap & allocator retention (`heaptrack` + `Private_Dirty`):**
   - C++/Qt hot paths (`QStringView`, `reserve()`, `const&`, `std::move`, avoiding redundant `QImage` format copies).
   - Verify `QCache<ImageId, QImage>` cost uses `image.sizeInBytes()`.
   - Evaluate SQLite `PRAGMA cache_size` impact on RAM vs. 10k-node query latency.
   - Benchmark `MALLOC_ARENA_MAX=2` empirically first; if beneficial, add `#if defined(__GLIBC__)` `mallopt(M_ARENA_MAX, 2)` in `main.cpp` and place `malloc_trim(0)` only at quiescent points (vault close, dictionary unload, minimize hibernation — never on keystrokes).
4. **Eliminate Main Thread CPU hotspots (`perf` + benchmarks):**
   - Hoist `static const QRegularExpression`, batch `NodeTreeModel` updates, keep heavy work off the UI thread.
5. **Update `docs/working/PERF_BASELINE.md`:** Append a `Baseline vs. Post-M5.4` comparison table for every metric.

---

## M5.5 — Milestone M5 Review Gate

1. **File-size & modularity audit (`wc -l`):** Verify compliance with `docs/living/CONVENTIONS.md` §2.1 (~200–450 target range; schedule dedicated refactor if any edited file exceeded ~450–500 lines with mixed responsibilities).
2. **Full verification matrix:**
   - `clang-format` clean on all modified files.
   - 0 errors, 0 warnings (`-Wall -Wextra -Wpedantic`) across `debug`, `debug-asan`, and `release` (`-O2`/`-O3` + LTO per `NFR-01`).
   - 100% of unit tests + `test_qa_soak` passing in `debug-asan` and `release`.
3. **Real graphical session validation (closing the `offscreen` gap):**
   - Manual KDE Plasma check on the `release` binary: idle `VmRSS` / `Private_Dirty`, clipboard image paste, spell-check toggle + context menu, minimize hibernation, `radeontop` VRAM check, and zero animations (`ADR 0005`).
4. **Archive & Tag:**
   - Move `docs/working/M5_PERF_PLAYBOOK.md` and `docs/working/PERF_BASELINE.md` into `docs/working/archive/`.
   - Update `docs/working/HANDOFF.md` (strictly `<= 25` lines) and check off `M5.1`–`M5.5` in `docs/working/ROADMAP.md`.
   - Wait for explicit user confirmation before creating annotated tag `v0.5.0-beta.1`.
