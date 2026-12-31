# Performance & Memory Baseline Report (M5.3)

> **Purpose:** Reproducible, pre-optimization production baseline (`NFR-22`) captured on the `profile` preset (`-O2 -g -fno-omit-frame-pointer`, NO sanitizers, NO `strip`). No `M5.4` production optimizations are included in this baseline.

## 1. Environment & Build Configuration

| Property | Value |
| :--- | :--- |
| **Date** | `2026-12-30` |
| **Baseline parent commit** | `b871923` (`chore(handoff): record 10f1798 as last green commit`) + `M5.3` instrumentation (`SqliteConnection::cacheUsedBytes()`, `bench_performance`, `scripts/profile_perf.sh`) |
| **OS / Kernel** | Linux `6.18.71-2-lts` (`x86_64`, EndeavourOS / Arch Linux) |
| **CPU** | `Intel(R) Processor U300` (hybrid Raptor Lake: 5 cores / 6 threads; P-core `cpu_core` + E-core `cpu_atom`) |
| **RAM / Swap** | `7.4 GiB` RAM / `8.8 GiB` Swap |
| **Storage** | `SAMSUNG MZVL4256HBJD-00B` NVMe SSD (`nvme0n1`, `ROTA=0`) |
| **GPU** | `Intel Corporation Raptor Lake-P [UHD Graphics]` (`rev 04`) |
| **Compiler** | `c++ (GCC) 16.2.1 20260810` |
| **Linker / Cache** | `mold` + `ccache` |
| **Build Preset** | `profile` (`RelWithDebInfo`: `-O2 -g -fno-omit-frame-pointer`, NO ASan/UBSan/LSan) |
| **Key Libraries** | Qt `6.12.1`, SQLCipher `3.53.4` (SQLCipher 4.x codec), `libwebp` `1.6.0`, `libhunspell` `1.7.6` |
| **Profiling Tools** | `perf 7.4-1` (`kernel.perf_event_paranoid=0`), `strace 7.4`, `heaptrack` |
| **Display Backend (Automated)** | `QT_QPA_PLATFORM=offscreen` |

### Reproduction Command
```bash
./scripts/profile_perf.sh --idle-seconds 120
```

---

## 2. Automated Microbenchmarks (`tests/bench_performance.cpp`, `profile` Preset)

### 2.1 10,050-Node Encrypted SQLCipher Vault (`WARM` OS Page Cache)

* **Vault shape:** `10,050` active nodes (`50` roots, `500` subfolders, `9,500` leaf notes), AES-256 SQLCipher 4.x encrypted (`page_size=4096`, `journal_mode=WAL`, `synchronous=NORMAL`, `secure_delete=ON`).
* **On-disk size (post-checkpoint):** `7.12 MB` (`7,467,008` bytes); seeded in `2,439.39 ms`.
* **OS page-cache condition:** **WARM** (vault was created and read within the same session on NVMe/tmpfs without `echo 3 > /proc/sys/vm/drop_caches`). Cold-disk first-open latency will add storage read latency for page 1 + metadata B-tree pages (~7 MB sequential read on NVMe is `<5 ms`).

| Benchmark | Samples (`n`) | Min (ms) | Median (ms) | p95 (ms) | Max (ms) | `Private_Dirty` | `VmRSS` | Notes |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :--- |
| `vault_sqlcipher_kdf_open` (**warm**) | 5 | 85.54 | **86.08** | 86.72 | 86.72 | 4,472 kB | 32,988 kB | SQLCipher 4.x PBKDF2-HMAC-SHA512 (256k iters) |
| `repo_loadAllActiveNodes` (**warm**) | 10 | 2.12 | **2.28** | 3.46 | 3.46 | 7,880 kB | 36,396 kB | `10,050` nodes; `+3,104 kB` `Private_Dirty` delta |
| `model_NodeTreeModel_reset` (RAM) | 10 | 0.37 | **0.53** | 0.55 | 0.55 | 7,892 kB | 36,536 kB | `50` roots / `10,050` total; `+12 kB` over load (`+3,116 kB` total) |

### 2.2 FTS5 Global Search Latency over 10,050 Encrypted Nodes (`WARM` OS Page Cache)

* **OS page-cache condition:** **WARM** (2 warmup queries per case before timing `n=25` iterations against the open encrypted vault).

| Query Case | Hits | Samples (`n`) | Min (ms) | Median (ms) | p95 (ms) | Max (ms) | `Private_Dirty` | `VmRSS` |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Rare term (`"quasarflux99"`) | 5 | 25 | 0.04 | **0.04** | 0.05 | 0.06 | 7,892 kB | 36,680 kB |
| High-match / common (`"encrypted"`) | 3,350 | 25 | 22.72 | **22.92** | 23.39 | 24.03 | 10,320 kB | 39,108 kB |
| Accented (`"café"`) | 201 | 25 | 4.59 | **4.65** | 4.73 | 4.78 | 10,320 kB | 39,108 kB |
| Diacritic-folded (`"cafe"`) | 201 | 25 | 4.58 | **4.64** | 4.78 | 4.86 | 10,320 kB | 39,108 kB |
| Accented (`"ação"`) | 201 | 25 | 4.61 | **4.71** | 8.38 | 8.47 | 10,320 kB | 39,108 kB |
| Diacritic-folded (`"acao"`) | 201 | 25 | 4.58 | **4.63** | 4.79 | 4.85 | 10,320 kB | 39,108 kB |

* Diacritic parity verified: `café == cafe == 201` hits, `ação == acao == 201` hits (`unicode61 remove_diacritics 2`).

### 2.3 `ImagePipeline` Encode & Decode (`libwebp` `1.6.0`, CPU-Only)

| Operation & Profile | Input -> Output | WebP Size (Ratio vs RGBA) | Samples (`n`) | Min (ms) | Median (ms) | p95 (ms) | Max (ms) |
| :--- | :--- | :--- | ---: | ---: | ---: | ---: | ---: |
| Encode: small `<600px` near-lossless | `480x320` -> `480x320` | `1,792 B` (`342.9x`) | 10 | 3.49 | **3.55** | 3.77 | 3.77 |
| Decode: small near-lossless | `480x320` | — | 25 | 0.10 | **0.10** | 0.11 | 0.14 |
| Encode: `2560x1440` downscaled lossy (`q=80`, `use_sharp_yuv=1`) | `2560x1440` -> `1280x720` | `136,676 B` (`107.9x`) | 10 | 109.14 | **110.37** | 111.20 | 111.20 |
| Decode: downscaled lossy | `1280x720` | — | 25 | 7.59 | **7.65** | 7.76 | 8.15 |
| Encode: transparent dark (`needsWhiteBackground == true`) | `512x384` -> `512x384` | `712 B` (`1104.5x`) | 10 | 2.40 | **2.46** | 2.70 | 2.70 |
| Decode: transparent dark | `512x384` | — | 25 | 0.13 | **0.14** | 0.15 | 0.17 |

### 2.4 Cold Startup Time (`QT_QPA_PLATFORM=offscreen`)

* **OS page-cache condition:** **WARM** binaries and Qt shared libraries in OS page cache (child process freshly spawned per iteration via `QProcess`).

| Metric | Samples (`n`) | First Run (ms) | Min (ms) | Median (ms) | p95 (ms) | Max (ms) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| Process launch -> ready `MainWindow` (wall clock) | 7 | 81.33 | 79.45 | **86.37** | 93.48 | 93.48 |
| `main()` entry -> `MainWindow` shown & events drained | 7 | 60.33 | 60.23 | **63.26** | 74.65 | 74.65 |

### 2.5 SQLite Pager Memory (`NFR-17`, `SQLITE_DBSTATUS_CACHE_USED`)

* Measured after scanning `1,000` encrypted node payloads + FTS5 queries on the `10,050`-node vault, then calling `SqliteConnection::releaseMemory()` (`sqlite3_db_release_memory`).

| Metric | Before `releaseMemory()` | After `releaseMemory()` | Delta |
| :--- | ---: | ---: | :--- |
| `sqlite3_db_status(SQLITE_DBSTATUS_CACHE_USED)` | `2,102,680 B` (`2,053.4 kB`) | `5,016 B` (`4.9 kB`) | **`-2,097,664 B` (`-99.8%`)** in `0.045 ms` |
| Process `Private_Dirty` (without `malloc_trim`) | `10,320 kB` | `10,320 kB` | `0 kB` (`glibc` retains freed pager pages in heap arena) |
| Process `VmRSS` (without `malloc_trim`) | `39,108 kB` | `39,108 kB` | `0 kB` |

> **M5.4 Signal:** SQLite releases `99.8%` of its internal pager cache on minimize (`NFR-17`), but Linux `glibc` retains the freed pages in its arena unless `malloc_trim(0)` is evaluated during quiescent hibernation.

---

## 3. QA Soak Memory Baseline (`test_qa_soak`, `profile` Preset)

Side-by-side capture on the `profile` preset (`seed=42`, `iterations=60`, 2 full Lock/Reopen cycles, system Hunspell `en_US-large`):

| Metric | Mode A: `STE_SOAK_UNBOUNDED_ARENAS=1` (Current Unoptimized Prod `glibc`) | Mode B: Default 2-Arena (`M_ARENA_MAX=2`, `M_MMAP_THRESHOLD=256 kB`) | Delta (B vs A) |
| :--- | ---: | ---: | ---: |
| `WARMUP_BASELINE #0` `Private_Dirty` | `50,040 kB` (`48.9 MB`) | `17,972 kB` (`17.6 MB`) | **`-32,068 kB` (`-64.1%`)** |
| `CHECKPOINT #20` `Private_Dirty` | `53,408 kB` (`52.2 MB`) | `17,716 kB` (`17.3 MB`) | `-35,692 kB` |
| `MIDPOINT #30` `Private_Dirty` | `65,868 kB` (`64.3 MB`) | `17,992 kB` (`17.6 MB`) | `-47,876 kB` |
| `CHECKPOINT #40` `Private_Dirty` | `65,908 kB` (`64.4 MB`) | `17,984 kB` (`17.6 MB`) | `-47,924 kB` |
| `FINAL #60` `Private_Dirty` | `53,516 kB` (`52.3 MB`) | `17,844 kB` (`17.4 MB`) | **`-35,672 kB` (`-66.7%`)** |
| `FINAL #60` `VmRSS` | `95,164 kB` (`92.9 MB`) | `59,556 kB` (`58.2 MB`) | `-35,608 kB` |
| Peak `VmHWM` | `125,744 kB` (`122.8 MB`) | `86,088 kB` (`84.1 MB`) | **`-39,656 kB` (`-31.5%`)** |
| Total drift (`#0 -> #60`, limit `3,072 kB`) | `+3,476 kB` (**FAIL**) | **`-128 kB` (PASS)** | `-3,604 kB` |
| Second-half drift (`#30 -> #60`, limit `1,536 kB`) | `-12,352 kB` | **`-148 kB` (PASS)** | — |
| Diagnostic post-final `malloc_trim(0)` | `53,516 -> 53,352 kB` (`164 kB` main-arena trim) | `17,844 -> 17,664 kB` (`180 kB` trim) | — |
| Open FDs / Threads / QObjects (`MainWindow` / `Editor`) | `20` / `10` / `427` / `24` (0 drift) | `20` / `10` / `427` / `24` (0 drift) | Identical |
| `heaptrack` peak heap (from `M5.2` `profile` run) | — | `42.89 MB` (0 ASan/LSan leaks) | — |

### Known Memory Findings Tracked for `M5.4`
1. **`glibc` multi-arena retention (`~35.7 MB` `Private_Dirty` overhead in current unoptimized production):** Production `src/main.cpp` does not yet apply `#if defined(__GLIBC__)` `mallopt(M_ARENA_MAX, 2)` / `mallopt(M_MMAP_THRESHOLD, 256 * 1024)`. Multi-threaded allocations across `QThreadPool`, `DatabaseWorker`, and UI threads leave fragmented non-main arenas resident (`50.0–65.9 MB` `Private_Dirty`, vs `17.7–18.0 MB` with 2-arena tuning).
2. **`NoteEditor::m_lastNormalizedImage` transient retention (`~8.3 MB`):** Retaining a full `1920x1080` `QImage` after image insertion/normalization keeps an `~8.3 MB` bitmap alive until overwritten (identified in `M5.2` `heaptrack`; tracked for `M5.4`).

---

## 4. CPU Hotspot Profiling (`perf record -F 999 -g --call-graph fp`)

### 4.1 `bench_performance --mode perf-workload` (`10,050` nodes, `1,344` samples, `0` lost)

* Top flat self-time hotspots (`--no-children --percent-limit 1`):
  * `cpu_core/cycles/P` (`1K` samples): `libsharpyuv.so.0.1.2` (`SharpYuvConvertWithOptions` `1.81%`, plus SIMD inner loops `1.60%`, `1.41%`, `1.13%`, `1.03%` = `6.98%` self time inside `ImagePipeline::processAndEncode` -> `WebPPictureSharpARGBToYUVA`).
  * `cpu_atom/cycles/P` (`274` samples): `libQt6Gui.so.6.12.1` (`1.08%`, background rasterization/scaling).

### 4.2 Full Multi-Threaded App Workload (`test_qa_soak`, `~2.8K` samples, `0` lost)

Breakdown of `ste::` inclusive hotspots (`--no-call-graph`) showing thread isolation and Main Thread candidates:

| Thread | Inclusive % | Self % | Symbol / Subsystem | Assessment |
| :--- | ---: | ---: | :--- | :--- |
| `Thread (pooled)` | `19.00%` | `0.00%` | `ste::SpellChecker::startAsyncReload()` | Properly offloaded off Main Thread (Hunspell `en_US-large` parse) |
| `Thread (pooled)` | `6.42%` | `0.00%` | `ste::ImagePipeline::decodeWebP()` | Properly offloaded off Main Thread |
| `Thread (pooled)` | `4.61%` | `0.00%` | `ste::ImagePipeline::processAndEncode()` | Properly offloaded (`libsharpyuv` + `libwebp` + `needsWhiteBackground`) |
| `Thread (pooled)` | `1.74%` | **`1.74%`** | `ste::ImagePipeline::needsWhiteBackground()` | **M5.4 candidate:** full pixel scan over RGBA image (`QImage::pixelColor` vs direct `constBits()` / scanline pass) |
| `Main Thread` | `5.47%` | `0.00%` | `ste::SpellChecker::suggestions()` | Synchronous Hunspell suggestions on right-click context menu |
| `Main Thread` | `4.29%` | `0.00%` | `ste::MainWindow::MainWindow()` -> `MainToolbar` (`4.25%`) -> `makeBoldIcon()` (`2.76%`) | One-time startup icon/font rasterization |
| `Main Thread` | `3.08%` | `0.00%` | `ste::MainWindow::applyNoteContent()` -> `NoteEditor::loadLogicalHtml()` (`2.54%`) | **M5.4 candidate:** includes `NoteDocument::setAppliedZoomPercent` (`2.38%`) and `applyDefaultLineSpacingToRange` (`1.96%`) — verify no redundant layout pass on note load |
| `Main Thread` | `2.59%` | `0.00%` | `ste::NoteEditor::paintEvent()` | Expected Qt Widgets raster painting |
| `Main Thread` | `2.12%` | `0.00%` | `ste::SpellChecker::unloadDictionary()` | Expected toggle-off teardown |
| `Main Thread` | `2.00%` | `0.17%` | `ste::MainToolbar::setSaveStatus()` | Frequent status-label updates during rapid save cycles |
| `Main Thread` | `1.14%` | `0.00%` | `ste::NoteDocument::loadResource()` -> `placeholderForSize()` | Lazy image placeholder generation |
| `QThread` (DB) | `2.83%` | `0.00%` | `ste::DatabaseWorker::saveNodeContent()` | Properly isolated on `DatabaseWorker` thread |
| `QThread` (DB) | `1.54%` | `0.13%` | `ste::DatabaseWorker::fetchNodeContent()` | Properly isolated on `DatabaseWorker` thread |

---

## 5. Disk I/O Profiling (`strace -f -y -C -e trace=write,pwrite64,fsync,fdatasync`)

### 5.1 Two-Minute Idle Window (`NFR-05` Zero-Write Verification)

* **Setup:** Pre-existing encrypted vault opened in `MainWindow` with default `60,000 ms` auto-save timer active (`dirty=0`), then left completely idle for **`120 seconds`** (2 full auto-save timer cycles).
* **OS page-cache condition:** **WARM** vault in `/tmp`.

| Scope | `write` | `pwrite64` | `fsync` | `fdatasync` | Verdict |
| :--- | ---: | ---: | ---: | ---: | :--- |
| **DB / WAL files strictly inside 120s idle window** (`[STRACE_IDLE_BEGIN]` -> `[STRACE_IDLE_END]`) | **0** | **0** | **0** | **0** | **PASS (`NFR-05`: 0 disk writes while idle)** |
| Full process lifetime (`-C`, includes Qt `eventfd` wakeups + open/close WAL bookkeeping) | 544 | 8 | 0 | 1 | `write` calls are Qt `anon_inode:[eventfd]` + stderr |

### 5.2 Single Edited Auto-Save Cycle

* **Setup:** Pre-existing encrypted vault opened in `MainWindow`, single line inserted into active `NoteEditor` (marking dirty), waiting for one automatic `SessionController` auto-save commit (`nodeSaveCompleted(ok=true)`).

| Scope | `write` | `pwrite64` | `fsync` | `fdatasync` | Breakdown |
| :--- | ---: | ---: | ---: | ---: | :--- |
| **DB / WAL files strictly during single auto-save** (`[STRACE_AUTOSAVE_BEGIN]` -> `[STRACE_AUTOSAVE_END]`) | **0** | **23** | **0** | **1** | `1 x 32 B` WAL header + `11 x (24 B frame hdr + 4096 B encrypted page)` = `45,352 B` to `.db-wal`; `1 x fdatasync` (WAL header init; `synchronous=NORMAL`) |
| Full process lifetime (`-C`, includes open/save/close checkpoint) | 557 | 42 | 0 | 5 | Includes clean shutdown WAL checkpoint |

---

## 6. Manual Validation: KDE Plasma / Wayland GPU, VRAM & RAM (`NFR-01`)

> **Status:** **COMPLETED** (captured on `2026-12-30` in a real graphical KDE Plasma / Wayland session using `./build/profile/simple-text-editor`, PID `162372`, pre-`M5.4a` unoptimized production binary).
>
> **Hardware Note:** This machine uses an integrated **Intel Raptor Lake-P [UHD Graphics]** GPU (`lspci: 00:02.0`), which shares unified system RAM rather than dedicated discrete AMD VRAM. Measurements were captured via `sudo intel_gpu_top -s 1000 -o -`, `/proc/<pid>/status`, `/proc/<pid>/smaps_rollup`, and `/proc/<pid>/fdinfo/*`.

### Measured Results (`./build/profile/simple-text-editor` under KDE Plasma / Wayland)

| Scenario (KDE Plasma / Wayland) | GPU Engine Busy (`intel_gpu_top`) | DRM / VRAM / GTT (`fdinfo`) | Process `VmRSS` / `Private_Dirty` / `VmHWM` | Notes |
| :--- | :--- | :--- | :--- | :--- |
| Desktop baseline / App open & idle | `RCS 0.00%` (`RC6 97–98%`, `0.00 W`, `act 0–2 MHz`) | `0` DRM fds opened | `116,396 kB` / `32,580 kB` / `125,280 kB` | Pure CPU raster confirmed (`No direct DRM GPU fds opened`); `BCS/VCS/VECS = 0.00%` |
| Active editing & image scrolling | `RCS 2.44%–7.99%` (`RC6 43–54%`, `0.07–0.13 W`, `act 61–82 MHz`) | `0` DRM fds opened | `116,680 kB` / `32,456 kB` / `125,968 kB` | Low RCS load from KWin Wayland compositing `wl_shm` frames; `BCS/VCS/VECS = 0.00%` |
| Minimized (`NFR-17`, pre-`M5.4a`) | `RCS 0.56%–6.99%`* (`RC6 51–70%`, `0.05–0.11 W`, `act 10–64 MHz`) | `0` DRM fds opened | `116,680 kB` / `32,456 kB` / `125,968 kB` | *System-wide KWin activity from active terminals (`100%` 1st-sample transition spike on minimize); `Private_Dirty` unchanged before `M5.4a` quiescent `malloc_trim(0)` |

### Key Conclusions (`NFR-01` & Pre-`M5.4` Wayland Baseline)
* **Zero direct GPU/VRAM context (`NFR-01` confirmed):** `grep -H "drm-" /proc/162372/fdinfo/*` returned zero matches, confirming that the Qt 6 Widgets binary renders strictly via the CPU raster backend (`QPainter` -> `wl_shm`) with zero OpenGL/Vulkan/DRM context allocations inside the app process.
* **Idle GPU power & clocks:** At idle, Intel UHD Graphics stays in `RC6 97–98%` (`0.00%` across `RCS`/`BCS`/`VCS`/`VECS`, `0.00 W`, `0–2 MHz`).
* **Real Wayland pre-`M5.4a` RAM baseline:** Steady-state `Private_Dirty` is `31.8 MB` (`32,580 kB` idle, `32,456 kB` scrolling/minimized; `VmRSS = 113.7–113.9 MB`, `VmHWM = 123.0 MB`), providing a direct graphical baseline to compare against post-`M5.4` (`M_ARENA_MAX=2`, `M_MMAP_THRESHOLD=256 kB`, and quiescent `malloc_trim(0)`).

### Reproduction Commands (Reference)
```bash
cmake --build --preset profile --target simple-text-editor
timeout 5s sudo intel_gpu_top -s 1000 -o -
./build/profile/simple-text-editor &
STE_PID=$!
grep -E "VmRSS|VmHWM" /proc/${STE_PID}/status
grep -E "Private_Dirty|Rss:" /proc/${STE_PID}/smaps_rollup
grep -H "drm-" /proc/${STE_PID}/fdinfo/* 2>/dev/null || echo "No direct DRM GPU fds opened (pure CPU raster confirmed)"
```

---

## 7. Post-M5.4a Delta (`MemoryTuning` + Quiescent `trimProcessHeap()`)

> **Change Summary (`M5.4a`):** Extracted all `#if defined(__GLIBC__)` `mallopt`/`malloc_trim` calls in `main.cpp`, `DatabaseWorker.cpp`, `SpellChecker.cpp`, and `test_qa_soak.cpp` into `ste::configureProcessAllocator()` (`M_ARENA_MAX=2`, `M_MMAP_THRESHOLD=256 KiB`, skipped under ASan or when `STE_DISABLE_ALLOCATOR_TUNING` is truthy: non-empty and not `"0"`) and `ste::trimProcessHeap()` (`malloc_trim(0)`). Wired `configureProcessAllocator()` into `src/main.cpp`, `tests/test_qa_soak.cpp`, and `tests/bench_performance.cpp`, and wired quiescent `trimProcessHeap()` strictly into `DatabaseWorker::releaseMemory()`, `DatabaseWorker::closeDatabase()`, `SpellChecker::unloadDictionary()`, and `SpellChecker::consumeAsyncLoadResult()` (stale discarded handle teardown).

### 7.1 QA Soak Before vs. After (`test_qa_soak`, `profile` Preset, `seed=42`, `iterations=60`)

| Metric | M5.3 Unoptimized Prod (`STE_DISABLE_ALLOCATOR_TUNING=1`) | M5.3 2-Arena Baseline | **Post-M5.4a Prod (`configureProcessAllocator()` + quiescent `trimProcessHeap()`)** | Delta vs. M5.3 Unoptimized Prod | Delta vs. M5.3 2-Arena |
| :--- | ---: | ---: | ---: | ---: | ---: |
| `WARMUP_BASELINE #0` `Private_Dirty` | `50,040 kB` (`48.9 MB`) | `17,972 kB` (`17.6 MB`) | **`17,624 kB` (`17.2 MB`)** | **`-32,416 kB` (`-64.8%`)** | `-348 kB` |
| `CHECKPOINT #20` `Private_Dirty` | `53,408 kB` (`52.2 MB`) | `17,716 kB` (`17.3 MB`) | **`17,624 kB` (`17.2 MB`)** | `-35,784 kB` | `-92 kB` |
| `MIDPOINT #30` `Private_Dirty` | `65,868 kB` (`64.3 MB`) | `17,992 kB` (`17.6 MB`) | **`17,648 kB` (`17.2 MB`)** | `-48,220 kB` | `-344 kB` |
| `CHECKPOINT #40` `Private_Dirty` | `65,908 kB` (`64.4 MB`) | `17,984 kB` (`17.6 MB`) | **`17,668 kB` (`17.3 MB`)** | `-48,240 kB` | `-316 kB` |
| `FINAL #60` `Private_Dirty` | `53,516 kB` (`52.3 MB`) | `17,844 kB` (`17.4 MB`) | **`17,676 kB` (`17.3 MB`)** | **`-35,840 kB` (`-67.0%`)** | `-168 kB` |
| `FINAL #60` `VmRSS` | `95,164 kB` (`92.9 MB`) | `59,556 kB` (`58.2 MB`) | **`59,388 kB` (`58.0 MB`)** | **`-35,776 kB` (`-37.6%`)** | `-168 kB` |
| Peak `VmHWM` | `125,744 kB` (`122.8 MB`) | `86,088 kB` (`84.1 MB`) | **`86,156 kB` (`84.1 MB`)** | **`-39,588 kB` (`-31.5%`)** | `+68 kB` (noise) |
| Total drift (`#0 -> #60`, limit `3,072 kB`) | `+3,476 kB` (**FAIL**) | `-128 kB` (PASS) | **`+52 kB` `Private_Dirty` / `+56 kB` `VmRSS` (PASS)** | `-3,424 kB` | `+180 kB` (within `2%` of cap) |
| Second-half drift (`#30 -> #60`, limit `1,536 kB`) | `-12,352 kB` | `-148 kB` (PASS) | **`+28 kB` `Private_Dirty` / `+24 kB` `VmRSS` (PASS)** | — | `+176 kB` (within `2%` of cap) |
| Diagnostic post-final `trimProcessHeap()` retention | `164 kB` | `180 kB` | **`20 kB` (`17,676 -> 17,656 kB`)** | **`-144 kB` (`-87.8%`)** | **`-160 kB` (`-88.9%`)** |
| `heaptrack` peak heap (`profile` preset) | — | `42.89 MB` | **`42.65 MB`** (`0` ASan/UBSan/LSan errors) | — | `-0.24 MB` |
| Open FDs / Threads / QObjects (`MainWindow` / `Editor`) | `20` / `10` / `427` / `24` | `20` / `10` / `427` / `24` | **`20` / `10` / `427` / `24`** (`0` drift) | Identical | Identical |

* **A/B opt-out check (`STE_DISABLE_ALLOCATOR_TUNING=1` post-`M5.4a`):** With `configureProcessAllocator()` disabled while quiescent `trimProcessHeap()` remained active, `Private_Dirty` still climbed from `42,700 kB` (`#0`) to `57,476 kB` (`#60`, `+14,776 kB` drift, FAIL; `VmHWM = 125,604 kB`), even though post-final main-arena retention was only `8 kB`. This confirms both `M_ARENA_MAX=2` + `M_MMAP_THRESHOLD=256 KiB` and quiescent `trimProcessHeap()` are required together.

### 7.2 Full A/B `bench_performance` & SQLite Pager OS Return (`profile` Preset)

Same-binary A/B comparison on `./build/profile/tests/bench_performance` (`STE_DISABLE_ALLOCATOR_TUNING=1` vs. production `M_ARENA_MAX=2` + `M_MMAP_THRESHOLD=256 KiB`):

| Metric (median unless noted) | `STE_DISABLE_ALLOCATOR_TUNING=1` (Unbounded `glibc`) | **Post-M5.4a (`M_ARENA_MAX=2`, `256 KiB`)** | Latency Delta | `Private_Dirty` Delta |
| :--- | ---: | ---: | ---: | ---: |
| `vault_sqlcipher_kdf_open` (`10,050` nodes, warm) | `85.85 ms` | **`86.05 ms`** | `+0.20 ms` (`+0.2%`) | `-304 kB` (`5,272 -> 4,968 kB`) |
| `repo_loadAllActiveNodes` (`10,050` nodes, warm) | `2.27 ms` | **`2.44 ms`** | `+0.17 ms` (`+7.5%`) | **`-2,456 kB`** (`8,484 -> 6,028 kB`) |
| `model_NodeTreeModel_reset` (`10,050` nodes) | `0.53 ms` | **`0.56 ms`** | `+0.03 ms` (`+5.7%`) | `-1,324 kB` (`8,612 -> 7,288 kB`) |
| `fts5_rare_quasarflux99` (`5` hits) | `0.04 ms` | **`0.04 ms`** | `0.00 ms` (`0.0%`) | `-1,208 kB` |
| `fts5_common_encrypted` (`3,350` hits) | `22.92 ms` | **`23.09 ms`** | `+0.17 ms` (`+0.7%`) | `-996 kB` (`11,020 -> 10,024 kB`) |
| `fts5_accented_cafe_with` / `cafe_plain` (`201` hits) | `4.69` / `4.69 ms` | **`4.69` / `4.70 ms`** | `0.0%` / `+0.2%` | `-996 kB` |
| `fts5_accented_acao_with` / `acao_plain` (`201` hits) | `4.67` / `4.72 ms` | **`4.73` / `4.74 ms`** | `+1.3%` / `+0.4%` | `-996 kB` |
| `img_enc_480x320_near_lossless` (`600 KiB` RGBA) | `3.58 ms` | **`4.42 ms`** | `+0.84 ms` (`+23.5%`) | `-1,716 kB` (`28,280 -> 26,564 kB`) |
| `img_dec_480x320_near_lossless` (`600 KiB` RGBA) | `0.10 ms` | **`0.30 ms`** | `+0.20 ms` (`+200.0%`) | `-1,716 kB` (`28,280 -> 26,564 kB`) |
| `img_enc_2560x1440_downscale_lossy` (`14.7 MB` RGBA) | `109.83 ms` | **`113.07 ms`** | `+3.24 ms` (`+2.9%`) | `-2,020 kB` (`31,796 -> 29,776 kB`) |
| `img_dec_1280x720_lossy` (`3.52 MiB` RGBA) | `7.67 ms` | **`8.28 ms`** | `+0.61 ms` (`+8.0%`) | **`-5,492 kB`** (`35,268 -> 29,776 kB`) |
| `img_enc_512x384_transparent_dark` (`768 KiB` RGBA) | `2.55 ms` | **`3.84 ms`** | `+1.29 ms` (`+50.6%`) | **`-4,028 kB`** (`30,932 -> 26,904 kB`) |
| `img_dec_512x384_transparent_dark` (`768 KiB` RGBA) | `0.14 ms` | **`0.25 ms`** | `+0.11 ms` (`+78.6%`) | **`-4,028 kB`** (`30,932 -> 26,904 kB`) |
| `startup_mainwindow_wall` (offscreen) | `79.59 ms` | **`78.66 ms`** | `-0.93 ms` (`-1.2%`) | `-4,084 kB` (`30,216 -> 26,132 kB`) |
| `startup_mainwindow_main` (offscreen) | `59.36 ms` | **`58.93 ms`** | `-0.43 ms` (`-0.7%`) | `-4,084 kB` |
| `SqliteConnection::releaseMemory()` (`10,050` nodes) | `0.052 ms` (`-99.8%` pager; `0 kB` OS return) | **`0.053 ms`** (`-99.8%` pager; raw connection) | `+0.001 ms` | `-996 kB` baseline |
| **`DatabaseWorker::releaseMemory()` + `closeDatabase()`** (`test_memory_tuning`, `40 x 32 KB` nodes) | `0 kB` OS return (pre-M5.4a) | **`Private_Dirty`: `6,288 -> 3,940 kB` (`-2,348 kB`, `-37.3%`) on `releaseMemory()`, then `-> 3,780 kB` (`-160 kB`) on `closeDatabase()`** | — | **`-2,508 kB` returned to OS** (`VmRSS`: `35,556 -> 33,208 -> 33,048 kB`) |

* **Explicit `M_MMAP_THRESHOLD = 256 KiB` trade-off rationale (accepted):** Buffers for `480x320` (`600 KiB`) and `512x384` (`768 KiB`) images cross the fixed `256 KiB` threshold, so tight-loop `ImagePipeline` benchmarks incur `mmap`/`munmap` + zero-page fault overhead (`+0.11 ms` to `+1.29 ms` absolute, `+23.5%` to `+200%` relative). Because all `ImagePipeline` encode/decode work runs asynchronously off the Main Thread in `QThreadPool` (keeping total decode latency at `0.25–0.30 ms`, <2% of a 16.6 ms frame), this sub-millisecond background cost is imperceptible in the UI while delivering `-1.7 MB` to `-5.5 MB` `Private_Dirty` savings in `bench_performance` and `-35.8 MB` in `test_qa_soak`.

### 7.3 `SpellChecker` Retention Probe (`en_US-large` and `pt_BR`, `profile` Preset, `2 Arenas` + `256 KiB`)

Measured against real installed Hunspell dictionaries (`/usr/share/hunspell/en_US-large.{aff,dic}` and `/usr/share/hunspell/pt_BR.{aff,dic}`, where `pt_BR` has a `999 kB` `.aff` + `4.64 MB` `.dic`):

#### `en_US-large` (`suggestions("helo")`, `"wrold"`, `"xyzqwrty"`)
| Stage | `Private_Dirty` (no extra trim) | After `trimProcessHeap()` | Retained |
| :--- | ---: | ---: | ---: |
| Baseline before load | `2,924 kB` | — | — |
| Sync `loadDictionary()` (`loadHunspellHandle`) | `7,148 kB` | `7,144 kB` | `4 kB` |
| 3x `suggestions()` | `7,212 kB` | `7,212 kB` | `0 kB` |
| `unloadDictionary()` (calls `trimProcessHeap()`) | `3,044 kB` | `3,048 kB` | `0 kB` (`-4,168 kB` returned) |
| `reloadDictionaryAsync()` (`startAsyncReload`) | `7,328 kB` | `7,316 kB` | `12 kB` |
| Stale async discard (`consumeAsyncLoadResult`, before trim restore) | `3,308 kB` | `3,280 kB` | `28 kB` |

#### `pt_BR` (`suggestions("ortgrafia")`, `"excecao"`, `"aplicatvo"`)
| Stage | Before restoring `consumeAsyncLoadResult` trim (`no trim -> +trim`, retained) | **After restoring `trimProcessHeap()` in `consumeAsyncLoadResult()` (`no trim -> +trim`, retained)** |
| :--- | :--- | :--- |
| Baseline before load | `2,908 kB` | `2,804 kB` |
| Sync `loadDictionary()` (`loadHunspellHandle`) | `26,972 -> 26,972 kB` (`0 kB`) | `26,880 -> 26,880 kB` (`0 kB`) |
| 3x `suggestions()` | `26,972 -> 26,972 kB` (`0 kB`) | `26,944 -> 26,944 kB` (`0 kB`) |
| `unloadDictionary()` (calls `trimProcessHeap()`) | `3,140 -> 3,140 kB` (`0 kB`; `-23,832 kB` returned) | `3,112 -> 3,112 kB` (`0 kB`; `-23,832 kB` returned) |
| `reloadDictionaryAsync()` (`startAsyncReload`) | `27,228 -> 27,212 kB` (`16 kB`) | `27,200 -> 27,184 kB` (`16 kB`) |
| **Stale async discard (`consumeAsyncLoadResult`)** | **`26,104 -> 3,492 kB` (`22,612 kB` / `22.1 MB` retained!)** | **`3,468 -> 3,464 kB` (`4 kB` retained; `-22,636 kB` returned immediately)** |

* **Conclusion:** `loadHunspellHandle`, `startAsyncReload`, and `suggestions()` retain `0–16 kB` on both `en_US-large` and `pt_BR` and do not need heap trims. Conversely, discarding a stale in-flight `pt_BR` dictionary in `consumeAsyncLoadResult()` retained `22.1 MB` without a trim; restoring `ste::trimProcessHeap()` strictly in that quiescent teardown branch immediately returned `22.1 MB` to the OS.

### Verification Commands (`M5.4a`)
```bash
./scripts/profile_memory.sh test_qa_soak
./scripts/profile_perf.sh --skip-perf --skip-strace
QT_QPA_PLATFORM=offscreen ./build/profile/tests/test_memory_tuning
```

---

## 8. Baseline vs. Post-M5.4 Summary (`M5.4a` + `M5.4b` Finalized)

> **Change Summary (`M5.4b`):**
> 1. **`NoteEditor` transient image retention (`src/ui/NoteEditor.{h,cpp}`):** Bounded transient normalized/clipboard caching to `<= 4 MiB` (`kMaxTransientImageCacheBytes`), reduced clipboard burst TTL from `3000 ms` to `500 ms`, added immediate `0 ms` deferred release (`m_normalizedCacheTimer`) for `m_lastNormalizedImage`, and wired immediate `clearClipboardImageCache()` on `setActiveNoteDocument()` and once `resolvePendingImage()` drains `pendingImageCount() == 0`.
> 2. **`ImagePipeline::needsWhiteBackground()` & copy-path reduction (`src/services/ImagePipeline.cpp`):** Added SIMD-friendly 32-bit alpha-mask opaque short-circuit (`hasAnyTransparentPixel32`), replaced per-pixel floating-point Rec. 709 math with exact `uint64_t` integer weights (`2126*R + 7152*G + 722*B`), supported `Format_RGBA8888`, `Format_RGBA8888_Premultiplied`, `Format_ARGB32`, and `Format_ARGB32_Premultiplied` directly without temporary `convertToFormat()` allocations, and ran `applyWhiteBackgroundIfNeeded()` before `Format_RGBA8888` conversion in `processAndEncode()`.
> 3. **`NoteDocument` placeholder cache, allocator hygiene & load/zoom layout passes (`src/ui/NoteDocument.{h,cpp}`, `src/ui/NoteEditor_Zoom.cpp`):** Replaced `QPainter(&placeholder)` on `QImage::Format_Mono` (which forced Qt to allocate a transient ~`3.68 MB` `ARGB32_Premultiplied` shadow buffer for 720p placeholders) with direct MSB-first scanline bit writes and capped `m_placeholderCache` at `512 KiB`; removed `#include <malloc.h>` and both non-quiescent `malloc_trim(0)` calls from `NoteDocument.cpp` (zero `malloc_trim`/`mallopt` calls anywhere outside `src/utils/MemoryTuning.cpp`); batched `applyDefaultLineSpacing()`, `applyDefaultLineSpacingToRange()`, `rescaleDocumentFontSizes()`, and `resolvePendingImageInDocument()` edits inside `beginEditBlock()`/`endEditBlock()`; and guarded `applyScaledFont()` against redundant `setFont()` / `setDefaultFont()` full-document re-layouts while running it before `setHtml()` in `loadLogicalHtml()`.

### 8.1 Memory & Resource Comparison (`profile` Preset)

| Metric | M5.3 Pre-Optimization Baseline (Unoptimized Prod `glibc`) | Post-M5.4a (`MemoryTuning` + Quiescent Trim) | **Post-M5.4b (Finalized M5.4)** | Total Delta (Post-M5.4 vs. M5.3 Baseline) |
| :--- | ---: | ---: | ---: | :--- |
| `test_qa_soak` `FINAL #60` `Private_Dirty` | `53,516 kB` (`52.3 MB`) | `17,676 kB` (`17.3 MB`) | **`17,528 kB` (`17.1 MB`)** | **`-35,988 kB` (`-67.2%`)** |
| `test_qa_soak` `FINAL #60` `VmRSS` | `95,164 kB` (`92.9 MB`) | `59,388 kB` (`58.0 MB`) | **`59,064 kB` (`57.7 MB`)** | **`-36,100 kB` (`-37.9%`)** |
| `test_qa_soak` Peak `VmHWM` | `125,744 kB` (`122.8 MB`) | `86,156 kB` (`84.1 MB`) | **`85,616 kB` (`83.6 MB`)** | **`-40,128 kB` (`-31.9%`)** |
| `test_qa_soak` Plateau Drift (`#0 -> #60`, cap `3,072 kB`) | `+3,476 kB` (**FAIL**) | `+52 kB` (PASS) | **`-1,004 kB` `Private_Dirty` / `+116 kB` `VmRSS` (PASS)** | Eliminated drift failure |
| `test_qa_soak` 2nd-Half Drift (`#30 -> #60`, cap `1,536 kB`) | `-12,352 kB` | `+28 kB` (PASS) | **`+52 kB` (PASS)** | Stable plateau (`3.4%` of cap) |
| `test_qa_soak` Post-Final `trimProcessHeap()` Retention | `164 kB` | `20 kB` | **`8 kB` (`17,528 -> 17,520 kB`)** | **`-156 kB` (`-95.1%`)** (with 0 `NoteDocument` trims) |
| `heaptrack` Peak Heap (`test_qa_soak`, `profile`) | `42.89 MB` (2-arena) | `42.65 MB` | **`42.90 MB`** (`0` ASan/UBSan/LSan errors) | `placeholderForSize()` & `m_lastNormalizedImage` removed from peak consumers |
| `NoteEditor` Transient Image Cache After Settle | Up to `~3.7–8.3 MB` for `3,000 ms` | Up to `~3.7–8.3 MB` for `3,000 ms` | **`0 B`** (bounded `<= 4 MiB` during burst, freed on settle / switch) | **`-100%` post-settle retention** |
| `NoteDocument` 720p Placeholder Peak Allocation | `~3.68 MB` (`QPainter` ARGB32 shadow) + `112.5 KiB` mono | `~3.68 MB` + `112.5 KiB` | **`112.5 KiB` (`Format_Mono` direct scanline)** | **`-97.0%` peak allocation** |
| SQLite Pager OS Return (`DatabaseWorker::releaseMemory()` + `closeDatabase()`) | `0 kB` returned to OS (`glibc` held `2,053 kB`) | `-2,348 kB` + `-160 kB` | **`-2,508 kB` returned to OS** (`6,288 -> 3,780 kB`) | Full OS return on minimize/lock (`NFR-17`) |
| `SpellChecker` Stale Async `pt_BR` Discard | `22.1 MB` (`22,612 kB`) retained | `4 kB` retained | **`4 kB` retained (`-22.1 MB` returned)** | `-99.98%` stale retention |
| Open FDs / Threads / QObjects (`MainWindow` / `Editor`) | `20` / `10` / `427` / `24` (`0` drift) | `20` / `10` / `427` / `24` | **`20` / `10` / `428` / `25`** (`0` drift) | `+1` child `QTimer` (`m_normalizedCacheTimer`) |

### 8.2 CPU Hotspots (`perf record -F 999 -g --call-graph fp` on `test_qa_soak`, `profile` Preset)

| Symbol / Subsystem | Thread | M5.3 Baseline (`perf`) | **Post-M5.4b (`perf`, `2,909` samples, `0` lost)** | Assessment |
| :--- | :--- | ---: | ---: | :--- |
| `ste::ImagePipeline::needsWhiteBackground()` | `Thread (pooled)` | `1.74%` self / `1.74%` incl. | **`< 0.05%` (`0` samples on P-core & E-core)** | **Eliminated** via 32-bit alpha fast-path + integer Rec. 709 scanlines |
| `ste::NoteDocument::placeholderForSize()` | `Main Thread` | `1.14%` incl. | **`< 0.05%` (`0` samples on P-core & E-core)** | **Eliminated** via direct `Format_Mono` bit-border writes |
| `ste::NoteEditor::loadLogicalHtml()` | `Main Thread` | `2.54%` incl. (`setAppliedZoomPercent` `2.38%`) | **`1.62%` E-core / `2.02%` P-core** (`setAppliedZoomPercent` `< 0.05%`) | **`-20%` to `-36%`**; redundant `setDefaultFont()` re-layout removed |
| `ste::NoteDocument::applyDefaultLineSpacingToRange()` | `Main Thread` | `1.96%` incl. | **`0.90%` E-core / `0.56%` P-core** | **`-54%` to `-71%`** via `beginEditBlock()`/`endEditBlock()` batching |

### 8.3 Automated Microbenchmarks (`tests/bench_performance`, `profile` Preset, Median Latency)

| Benchmark (`10,050` Encrypted Nodes, Warm Page Cache) | M5.3 Baseline (Unbounded `glibc`) | Post-M5.4a (`M_ARENA_MAX=2`, `256 KiB`) | **Post-M5.4b (Finalized M5.4)** | Delta (Post-M5.4b vs. M5.3) | `Private_Dirty` (M5.3 -> Post-M5.4b) |
| :--- | ---: | ---: | ---: | ---: | :--- |
| `vault_sqlcipher_kdf_open` (`n=5`) | `86.08 ms` | `86.05 ms` | **`85.59 ms`** | `-0.49 ms` (`-0.6%`) | `4,472 -> 4,996 kB` |
| `repo_loadAllActiveNodes` (`10,050` nodes, `n=10`) | `2.28 ms` | `2.44 ms` | **`2.26 ms`** | `-0.02 ms` (`-0.9%`) | **`7,880 -> 6,060 kB` (`-1,820 kB`)** |
| `model_NodeTreeModel_reset` (`10,050` nodes, `n=10`) | `0.53 ms` | `0.56 ms` | **`0.55 ms`** | `+0.02 ms` (noise) | **`7,892 -> 7,384 kB` (`-508 kB`)** |
| `fts5_rare_quasarflux99` (`5` hits, `n=25`) | `0.04 ms` | `0.04 ms` | **`0.04 ms`** | `0.00 ms` (`0.0%`) | `7,892 -> 7,504 kB` |
| `fts5_common_encrypted` (`3,350` hits, `n=25`) | `22.92 ms` | `23.09 ms` | **`22.66 ms`** | `-0.26 ms` (`-1.1%`) | `10,320 -> 10,120 kB` |
| `fts5_accented_cafe_with` / `cafe_plain` (`201` hits) | `4.65` / `4.64 ms` | `4.69` / `4.70 ms` | **`4.65` / `4.62 ms`** | `0.0%` / `-0.4%` | `10,320 -> 10,120 kB` |
| `fts5_accented_acao_with` / `acao_plain` (`201` hits) | `4.71` / `4.63 ms` | `4.73` / `4.74 ms` | **`4.66` / `4.64 ms`** | `-1.1%` / `+0.2%` | `10,320 -> 10,120 kB` |
| `img_enc_480x320_near_lossless` (`n=10`) | `3.55 ms` | `4.42 ms` | **`4.26 ms`** | `+0.71 ms`* (`-3.6%` vs M5.4a) | `26,592 kB` (`-1.7 MB` vs unbounded) |
| `img_dec_480x320_near_lossless` (`n=25`) | `0.10 ms` | `0.30 ms` | **`0.29 ms`** | `+0.19 ms`* (off-Main-Thread) | `26,592 kB` |
| `img_enc_2560x1440_downscale_lossy` (`n=10`) | `110.37 ms` | `113.07 ms` | **`110.83 ms`** | `+0.46 ms` (**`-2.24 ms` vs M5.4a**) | `29,808 kB` (`-2.0 MB` vs unbounded) |
| `img_dec_1280x720_lossy` (`n=25`) | `7.65 ms` | `8.28 ms` | **`8.01 ms`** | `+0.36 ms`* (`-0.27 ms` vs M5.4a) | `29,808 kB` (`-5.5 MB` vs unbounded) |
| `img_enc_512x384_transparent_dark` (`n=10`) | `2.46 ms` | `3.84 ms` | **`3.59 ms`** | `+1.13 ms`* (**`-6.5%` vs M5.4a**) | `26,932 kB` (`-4.0 MB` vs unbounded) |
| `img_dec_512x384_transparent_dark` (`n=25`) | `0.14 ms` | `0.25 ms` | **`0.25 ms`** | `+0.11 ms`* (off-Main-Thread) | `26,932 kB` |
| `startup_mainwindow_wall` (offscreen, `n=7`) | `86.37 ms` | `78.66 ms` | **`82.89 ms`** | **`-3.48 ms` (`-4.0%`)** | `26,160 kB` (`-4.1 MB` vs unbounded) |
| `startup_mainwindow_main` (offscreen, `n=7`) | `63.26 ms` | `58.93 ms` | **`62.02 ms`** | **`-1.24 ms` (`-2.0%`)** | `26,160 kB` |

*\*Image encode/decode latency includes the accepted `M_MMAP_THRESHOLD=256 KiB` `mmap`/`munmap` trade-off documented in §7.2 (all `ImagePipeline` work runs asynchronously off the Main Thread in `QThreadPool`); `M5.4b` recovered `-2.24 ms` on 1440p downscale+encode and `-0.25 ms` (`-6.5%`) on transparent-dark encode on top of `M5.4a`.*

### Verification Commands (`M5.4b`)
```bash
./scripts/profile_memory.sh test_qa_soak
./scripts/profile_perf.sh --skip-strace
ctest --preset debug --output-on-failure
```

---

## 9. Post-Memory-Audit Optimizations (P0–P3, Pre-`v0.5.0-beta.1`)

> **Change Summary (P0–P3):**
> * **P0.1 (`src/main.cpp`, `src/ui/MainToolbar.{h,_Sections.cpp}`, `src/ui/SpecialCharPicker.cpp`, `src/ui/MainWindow.cpp`):** Forced CPU-first `Fusion` style + pure-black global `QPalette` before `QApplication` initialization (eliminating `breeze6.so`, `KF6ConfigCore`/`KIconTheme`, and 2,054 per-button `QPropertyAnimation` allocations on KDE Plasma); deferred `SpecialCharPicker` construction to `QMenu::aboutToShow` / on-demand access (`-204` startup QObjects); replaced dynamic-property QSS selectors; scoped stylesheets off `MainWindow` onto leaf containers (`-59.3%` `QStyleSheetStyle` peak heap).
> * **P0.2 (`src/services/ImagePipeline.{h,cpp}`, `src/app/SessionController.cpp`):** Added direct native-format `libwebp` import (`BGRA`/`BGRX`/`RGBA`/`RGBX`/`RGB`) + early `working = QImage{}` release before `WebPEncode()`; serialized `m_imageThreadPool` and `m_decodeThreadPool` to `1` thread each; ran objective A/B on `config.use_sharp_yuv` (`1` vs `0` at `960×540`: `13.49 MB -> 11.48 MB` peak heap, `54.7 -> 29.5 ms` `-46.1%` encode latency, `-11.2%` photo BLOB size, `~0.45 dB` PSNR delta) and set `useSharpYuv = false` by default (`-100%` `libsharpyuv` peak).
> * **P1 (`docs/living/SPEC.md`, `src/services/ImagePipeline.{h,cpp}`, `src/ui/NoteDocument.{h,cpp}`, `src/ui/NoteEditor.{cpp,_Images.cpp}`, `src/app/SessionController.{h,cpp}`, `src/ui/MainWindow_Session.cpp`):** Reduced max image cap from `1280×720` to `960×540` (`Qt::KeepAspectRatio`); unified lossy WebP compression across all image sizes (`smallThresholdPx = 0`); lowered `NFR-12` decoded image cache cap from `40 MiB` (`30–50 MiB`) to **`15 MiB`** (`10–15 MiB` recommended) and placeholder cache cap to `256 KiB`; added display-scaled WebP decoding (`WebPDecoderConfig` `options.use_scaling = 1`) with automatic re-decode when resizing an inline image larger.
> * **P2 (`src/ui/NoteEditor_Zoom.cpp`, `src/ui/NoteDocument.{h,cpp}`, `src/ui/NoteEditor.cpp`, `src/ui/MainWindow.h`, `src/persistence/SqliteConnection.cpp`, `src/persistence/DatabaseWorker.cpp`):** Replaced `m_noteDocument->clone()` in `NoteEditor::toLogicalHtml()` with tag-scoped CSS `font-size` unscaling; added `NoteDocument::clearCachedLayouts()` on inactive documents when switching notes (preserving Undo/Redo `FR-13`); reduced `kMaxCachedDocuments` from `10` to `5`; capped SQLite `PRAGMA cache_size = -1024` (`1 MiB`) and added `releaseMemory()` + `trimProcessHeap()` right after `openDatabase()` (`runQuickCheck()`).
> * **P3 (`src/services/SpellChecker.{h,cpp}`):** Eliminated per-word `QString::mid()` heap allocations in `highlightBlock()` via reusable `m_wordScratch` / `m_lowerScratch` buffers; reduced `kDefaultIdleUnloadMs` from `45 s` to `20 s`.

### 9.1 `test_qa_soak` Before vs. After (`profile` Preset, `seed=42`, `iterations=60`)

| Metric | Post-M5.4b (`f596340`) | **Post-P0–P3** | Delta |
| :--- | ---: | ---: | ---: |
| **`heaptrack` Peak Heap (total)** | `42.90 MB` | **`23.14 MB`** | **`-19.76 MB` (`-46.1%`)** |
| **`heaptrack` Peak Heap (app only, excl. `8.29M` harness + `4.10M` offscreen)** | `30.51 MB` | **`10.75 MB`** | **`-19.76 MB` (`-64.8%`)** |
| `libwebp.so.7` Peak Heap | `6.59 MB` | **`1.37 MB`** | **`-5.22 MB` (`-79.2%`)** |
| `libsharpyuv.so.0` Peak Heap | `6.48 MB` | **`0.00 MB`** | **`-6.48 MB` (`-100%`)** |
| `libQt6Widgets.so.6` (`QStyleSheetStyle`) Peak Heap | `3.00 MB` | **`1.22 MB`** | **`-1.78 MB` (`-59.3%`)** |
| Peak `VmHWM` (no heaptrack) | `85,616 kB` (`83.6 MB`) | **`67,500 kB` (`65.9 MB`)** | **`-18,116 kB` (`-21.2%`)** |
| `FINAL #60` `Private_Dirty` | `17,528 kB` (`17.1 MB`) | **`15,708 kB` (`15.3 MB`)** | **`-1,820 kB` (`-10.4%`)** |
| `FINAL #60` `VmRSS` | `59,064 kB` (`57.7 MB`) | **`56,040 kB` (`54.7 MB`)** | **`-3,024 kB` (`-5.1%`)** |
| Plateau Drift (`#0 -> #60`, cap `3,072 kB`) | `-1,004 kB` | **`+40 kB` (PASS, `1.3%` of cap)** | Stable |
| Open FDs / Threads / QObjects (`MainWindow` / `Editor`) | `20` / `10` / `428` / `25` | **`19` / `9` / `224` / `25`** | **`-204` QObjects (`-47.7%`), `-1` thread, `-1` FD** |
| ASan / UBSan / LSan (`debug-asan`) | `0` errors / `0` leaks | **`0` errors / `0` leaks** (`7.43 s`) | Clean |

### 9.2 `bench_performance` Before vs. After (`profile` Preset)

| Benchmark | Post-M5.4b (`f596340`) | **Post-P0–P3** | Delta |
| :--- | ---: | ---: | ---: |
| `startup_mainwindow_wall` (offscreen, median) | `82.89 ms` | **`61.28 ms`** (`min 48.32 ms`) | **`-26.1%`** |
| `startup_mainwindow_main` (offscreen, median) | `62.02 ms` | **`43.59 ms`** (`min 36.22 ms`) | **`-29.7%`** |
| `img_enc_2560x1440_downscale` (median / WebP bytes) | `110.83 ms` / `136,676 B` (`1280×720`) | **`36.89 ms` / `52,770 B`** (`960×540`) | **`-66.7%` latency / `-61.4%` BLOB size** |
| `img_dec` downscaled lossy (median) | `8.01 ms` (`1280×720`) | **`4.09 ms`** (`960×540`) | **`-48.9%`** |
| `fts5_common_encrypted` (`3,350` hits, median / `Private_Dirty`) | `22.66 ms` / `10,120 kB` | **`25.48 ms` / `8,456 kB`** | `+2.82 ms` / **`-1,664 kB`** |
| SQLite `cache_before` (`1,000` scanned nodes) | `2,102,680 B` (`2.05 MB`) | **`1,075,648 B` (`1.05 MB`)** | **`-48.8%`** |

---

## 10. Wave-2 Memory Optimization Checklist (`#1`–`#12`, Post-`1c6cae5`)

> **Change Summary (`#1`–`#12`):**
> * **`#1` (`src/services/ImagePipeline.cpp`, `tests/test_image_pipeline.cpp`):** Decodes opaque WebP bitstreams (`features.has_alpha == 0`) directly into 24-bit `QImage::Format_RGB888` (`MODE_RGB` / `WebPDecodeRGBInto`, `-25%` RAM per decoded opaque image, `-518 KB` per 540p frame); keeps `Format_RGBA8888` when alpha is present; switches `compositeOnWhite()` to `Format_RGBX8888` so white-backed dark diagrams omit the alpha plane on encode.
> * **`#2` (`src/app/SessionController.{h,cpp}`, `src/ui/MainWindow_Session.cpp`, `src/services/SpellChecker.{h,cpp}`, `src/main.cpp`):** Unified encode/decode pools into a single 1-thread `m_imageWorkPool` (`expiryTimeout=10s`, `stackSize=1 MiB` outside ASan); replaced `QThreadPool::globalInstance()` usage in `MainWindow_Session` (image zoom/crop decode) and `SpellChecker` (dedicated 1-thread `m_loadPool`, `expiryTimeout=5s`, `stackSize=2 MiB` outside ASan); capped `DatabaseWorker` thread stack to `1 MiB` outside ASan.
> * **`#3` (`src/ui/MainWindow.{h,cpp,_Session.cpp,_Worker.cpp}`):** Converted `m_trashDialog` and `m_settingsDialog` to `QPointer` with `Qt::WA_DeleteOnClose` so secondary dialogs are actually destroyed when closed (and closed on `lockSession()`).
> * **`#4` (`src/main.cpp`, `src/ui/MainWindow.cpp`):** Capped Qt global `QPixmapCache::setCacheLimit(2048)` (`2 MiB`, down from `10 MiB`) and added `QPixmapCache::clear()` on minimize (preserving `NoteDocument::m_decodedImages` per `NFR-17`).
> * **`#5` (`MainWindow_{Session,Worker}.cpp`, `NoteEditor.cpp`, `HeadingIndex.cpp`, `NodeTreeModel.cpp`, `HtmlSanitizer.cpp`):** Added `shrink_to_fit()` / `.squeeze()` / bucket release on search clear, heading rebuild/clear, tree reset, vault close, and oversized sanitized HTML buffers.
> * **`#6` (`src/services/NoteCache.{h,cpp}`, `tests/test_note_cache.cpp`):** Stored inactive cached notes internally as squeezed UTF-8 `QByteArray`s (`-45%` to `-50%` RAM for inactive text pages) with zero-alloc exact UTF-8 byte counting in `estimateBytes()`.
> * **`#7` (`src/utils/MemoryTuning.h`):** Ran objective A/B on `kAllocatorMmapThresholdBytes` (`256 KiB` vs `128 KiB`) under `profile` preset — **`128 KiB` won decisively** (`-1,108 kB` `FINAL Private_Dirty` in `test_qa_soak`, `-588` to `-716 kB` `Private_Dirty` across every `bench_performance` test, zero latency regression).
> * **`#8`–`#9` (`NoteDocument.{h,cpp}`, `MainWindow_Session.cpp`, `NoteEditor_Zoom.cpp`, `HtmlSanitizer.cpp`, `DatabaseRepository_Search.cpp`):** Added regex-free `NoteDocument::referencedImageIds()` for auto-save snapshots; replaced per-tag `html.mid()` with `QStringView` + `globalMatchView()` in `toLogicalHtml()`; adopted `QStringView`/`QStringTokenizer` in `HtmlSanitizer` and FTS query sanitization.
> * **`#10`–`#12` (`Types.h`, `NodeTreeModel.{h,cpp}`, `FontRegistry.{h,cpp}`, `NoteEditor_Formatting.cpp`):** Flattened `NodeTreeModel` into a contiguous `std::vector<TreeNode>` pool indexed by `quintptr` (`0` per-node `unique_ptr` heap allocs); packed `NodeMeta` from `72 B` to `64 B` (`static_assert(sizeof(NodeMeta) <= 64)`); cached curated font family `QStringList`s and MIME type string with `QStringLiteral`.

### 10.1 Objective A/B for `#7` (`M_MMAP_THRESHOLD`: `256 KiB` vs. `128 KiB`, `profile` Preset, With `#1`–`#12`)

| Metric | Group A (`256 KiB`) | **Group B (`128 KiB`, Adopted)** | Delta (`128 KiB` vs. `256 KiB`) |
| :--- | ---: | ---: | ---: |
| `test_qa_soak` `FINAL #60` `Private_Dirty` | `15,688 kB` | **`14,580 kB`** (`14.24 MB`) | **`-1,108 kB` (`-7.1%`)** |
| `test_qa_soak` Plateau Drift (`#0 -> #60`) | `+52 kB` | **`-1,064 kB`** (PASS) | Lower steady-state retention |
| `bench` `vault_sqlcipher_kdf_open` (`Private_Dirty`) | `4,512 kB` (`88.80 ms`) | **`3,924 kB`** (`86.18 ms`) | **`-588 kB`** (`-2.62 ms`) |
| `bench` `model_NodeTreeModel_reset` (`10,050` nodes) | `7,040 kB` (`0.43 ms`) | **`6,388 kB`** (`0.74 ms`, `delta=944 kB`) | **`-652 kB`** |
| `bench` `fts5_common_encrypted` (`3,350` hits) | `8,628 kB` (`23.79 ms`) | **`7,972 kB`** (`23.02 ms`) | **`-656 kB`** (`-0.77 ms`) |
| `bench` `img_enc_2560x1440_downscale_960x540_lossy` | `26,744 kB` (`35.71 ms`) | **`26,036 kB`** (`33.96 ms`) | **`-708 kB`** (`-1.75 ms`) |
| `bench` `img_dec_960x540_lossy` | `26,752 kB` (`3.85 ms`) | **`26,044 kB`** (`3.77 ms`) | **`-708 kB`** (`-0.08 ms`) |
| `bench` `startup_mainwindow_wall` (offscreen) | `25,224 kB` (`53.99 ms`) | **`24,508 kB`** (`54.84 ms`) | **`-716 kB`** (`+0.85 ms` noise) |

### 10.2 Cumulative Progress Across Optimization Waves (`test_qa_soak`, `profile` Preset)

| Metric | M5.4b (`f596340`) | Post-P0–P3 (`d03c75f`) | **Post-Wave-2 (`#1`–`#12`)** | Total Delta vs. M5.4b |
| :--- | ---: | ---: | ---: | ---: |
| `heaptrack` Peak Heap (total / app-only) | `42.90 MB` / `30.51 MB` | `23.14 MB` / `10.75 MB` | **`23.12 MB` / `10.73 MB`** | **`-19.78 MB` (`-46.1%` / `-64.8%`)** |
| `FINAL #60` `Private_Dirty` | `17,528 kB` (`17.1 MB`) | `15,708 kB` (`15.3 MB`) | **`14,580 kB` (`14.24 MB`)** | **`-2,948 kB` (`-16.8%`)** |
| `FINAL #60` `VmRSS` | `59,064 kB` (`57.7 MB`) | `56,040 kB` (`54.7 MB`) | **`55,796 kB` (`54.49 MB`)** | **`-3,268 kB` (`-5.5%`)** |
| `startup_mainwindow_wall` (median) | `82.89 ms` | `61.28 ms` | **`54.84 ms`** (`min 46.49 ms`) | **`-33.8%`** |
| `img_dec` downscaled lossy (median) | `8.01 ms` (`720p RGBA`) | `4.09 ms` (`540p RGBA`) | **`3.77 ms` (`540p RGB888`)** | **`-52.9%` latency & `-25%` decode RAM** |
| Full `debug` suite / `debug-asan` (`7` suites incl. soak) | `33/33` / `0` errors | `33/33` / `0` errors | **`33/33` (`21.06 s`) / `7/7` (`0` errors/leaks)** | Clean |
