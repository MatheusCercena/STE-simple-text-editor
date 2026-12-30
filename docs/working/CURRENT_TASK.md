# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M5.4b`
- **Title:** Optimize editor and image hot paths (`NoteEditor::m_lastNormalizedImage`, `ImagePipeline::needsWhiteBackground`, and `NoteDocument` load/zoom/cache paths) and finalize `Baseline vs. Post-M5.4` in `PERF_BASELINE.md`

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`, `src/ui/NoteEditor_Images.cpp`, `src/ui/NoteEditor_Zoom.cpp`, `src/ui/NoteEditor_Internal.h`, `src/services/ImagePipeline.h`, `src/services/ImagePipeline.cpp`, `src/ui/NoteDocument.h`, `src/ui/NoteDocument.cpp`, `docs/working/PERF_BASELINE.md`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/utils/MemoryTuning.h`, `src/services/NoteCache.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/working/M5_PERF_PLAYBOOK.md` (`Global Invariants` and `## M5.4`), `docs/living/SPEC.md` (`NFR-12`, `NFR-14`, `NFR-22`), `tests/test_image_pipeline.cpp`, `tests/test_image_insertion.cpp`, `tests/test_image_lazy_loading.cpp`, `tests/test_note_editor.cpp`

## Scope and Deliverables
1. **Eliminate `NoteEditor::m_lastNormalizedImage` transient `~8.3 MB` retention (`src/ui/NoteEditor*`):**
   - Review `m_lastNormalizedImage` and its lifecycle across image paste/insertion/normalization.
   - Bound its memory footprint or release it promptly after submission/downscaling (preserving clipboard paste/dedup behavior and all existing tests) so large `1920x1080` bitmaps do not stay resident unnecessarily.
   - Add or extend unit test assertions (`tests/test_image_insertion.cpp` or `tests/test_note_editor.cpp`) verifying `m_lastNormalizedImage` does not retain full-resolution bitmaps after insertion settles.
2. **Optimize `ImagePipeline::needsWhiteBackground` & image copy paths (`src/services/ImagePipeline.cpp`):**
   - Replace per-pixel `QImage::pixelColor()` calls in `needsWhiteBackground()` with a direct scanline (`constScanLine` / `QRgb`) pass over the already-normalized RGBA/ARGB32 buffer, avoiding unnecessary format conversions or deep copies while preserving identical luminance/alpha thresholding semantics.
   - Verify no regression in `tests/test_image_pipeline.cpp` (add edge-case coverage if needed) and measure encode latency before/after on `bench_performance`.
3. **Audit & optimize `NoteDocument` placeholder cache, allocator hygiene, load/zoom layout passes, and `QCache` costing (`src/ui/NoteDocument.{h,cpp}`, `src/ui/NoteEditor*.cpp`):**
   - Optimize `NoteDocument::m_placeholderCache` (full-res ~3.6 MB placeholders discovered in `M5.2`) to drastically reduce RAM usage while preserving exact layout dimensions without scrollbar jumps (`NFR-12`).
   - Remove `#include <malloc.h>` from `src/ui/NoteDocument.cpp` (line 24) and migrate or remove the direct `malloc_trim(0)` calls (lines 133 and 180) to `ste::trimProcessHeap()` (or remove them if they are non-quiescent / provide no measurable gain), ensuring zero direct `malloc_trim`/`mallopt` calls anywhere outside `src/utils/MemoryTuning.cpp`.
   - Verify `QCache<ImageId, QImage>` cost accurately accounts for `image.sizeInBytes()` (`NFR-12`) and evicts/clears deterministically on node switch.
   - Inspect `NoteEditor::loadLogicalHtml()` -> `NoteDocument::setAppliedZoomPercent()` / `applyDefaultLineSpacingToRange()` (flagged at `3.08%` Main Thread inclusive CPU in `M5.3` `perf`) and eliminate any redundant document layout pass or full-document re-application when zoom/spacing is already unchanged or can be batched cleanly.
   - Keep only changes backed by measured improvement or clear simplicity/correctness win (per `M5_PERF_PLAYBOOK.md` closed-loop workflow).
4. **Full before/after verification & `PERF_BASELINE.md` finalization:**
   - Re-run `./scripts/profile_memory.sh test_qa_soak` (`debug-asan` 0 errors/leaks + `profile` `heaptrack`) and `./scripts/profile_perf.sh --skip-strace` (`profile` microbenchmarks + `test_qa_soak` + `perf` hotspot check).
   - Append a `Baseline vs. Post-M5.4` summary table in `docs/working/PERF_BASELINE.md` covering memory (`Private_Dirty`, `VmRSS`, `VmHWM`, `heaptrack` peak, SQLite pager OS return), CPU hotspots (`perf`), and microbenchmark latencies.

## Files Allowed to Create/Edit
- `src/ui/NoteEditor.h`
- `src/ui/NoteEditor.cpp`
- `src/ui/NoteEditor_Images.cpp`
- `src/ui/NoteEditor_Zoom.cpp`
- `src/ui/NoteEditor_Internal.h`
- `src/services/ImagePipeline.h`
- `src/services/ImagePipeline.cpp`
- `src/ui/NoteDocument.h`
- `src/ui/NoteDocument.cpp`
- `tests/test_image_pipeline.cpp`
- `tests/test_image_insertion.cpp`
- `tests/test_image_lazy_loading.cpp`
- `tests/test_note_editor.cpp`
- `docs/working/PERF_BASELINE.md`

## Acceptance Criteria (Definition of Done)
- [ ] `NoteEditor::m_lastNormalizedImage` no longer retains unbounded full-resolution bitmaps after image insertion; unit tests verify the lifecycle.
- [ ] `ImagePipeline::needsWhiteBackground()` uses a direct scanline pass with identical behavioral output and all `test_image_pipeline` cases passing.
- [ ] `NoteDocument::m_placeholderCache` no longer retains full-res ~3.6 MB placeholders while preserving exact layout dimensions without scroll jumps (`NFR-12`).
- [ ] `src/ui/NoteDocument.cpp` has zero `#include <malloc.h>` or direct `malloc_trim(0)` calls (zero `malloc_trim`/`mallopt` outside `src/utils/MemoryTuning.cpp`).
- [ ] `NoteDocument` `QCache` byte costing (`sizeInBytes()`) and note-load/zoom layout paths are verified/optimized without visual or functional regressions.
- [ ] `./scripts/profile_memory.sh test_qa_soak` passes all 4 phases (`debug-asan` 0 errors/0 LSan leaks + `profile` `heaptrack`).
- [ ] `docs/working/PERF_BASELINE.md` contains the finalized `Baseline vs. Post-M5.4` comparison table from the `profile` preset.
- [ ] Build has 0 errors and 0 warnings; all tests pass (`ctest --preset debug --output-on-failure`).
