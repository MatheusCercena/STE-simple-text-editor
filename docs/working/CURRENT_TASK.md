# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M5.1`
- **Title:** Configure/verify profiling and sanitizer build presets (`debug-asan` and `profile`) plus automated CLI profiling script (`scripts/profile_memory.sh`)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `CMakePresets.json`
- **Header only (API contract — do NOT read `.cpp`):** `None`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/working/M5_PERF_PLAYBOOK.md` (`Global Invariants` and `## M5.1`), `CMakeLists.txt` (`STE_ENABLE_SANITIZERS`, compile/link flags)

## Scope and Deliverables
1. **`CMakePresets.json` (and `CMakeLists.txt` if flag updates are needed):**
   - Verify/configure `debug-asan` (`-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined`).
   - Add/verify `profile` (`RelWithDebInfo` with `-O2 -g -fno-omit-frame-pointer`, no sanitizers, unstripped DWARF symbols), plus corresponding `buildPresets` and `testPresets`.
2. **External library suppressions (`tests/lsan.supp`, only if needed):**
   - Suppress proven false-positive one-time leaks strictly in external system libraries (e.g., `libfontconfig`, `libdbus`, `libglib`), never in `ste::*` code.
3. **Automated profiling script (`scripts/profile_memory.sh`):**
   - Executable shell script accepting an optional target test name (default: `test_qa_soak` once added, or an existing test during `M5.1` verification).
   - Step 1: Build `debug-asan` and run target under `QT_QPA_PLATFORM=offscreen` with `LSAN_OPTIONS` (abort immediately on any ASan/LSan/UBSan error).
   - Step 2: Build `profile` preset.
   - Step 3: Run target under `heaptrack -o /tmp/ste_profile` with `QT_QPA_PLATFORM=offscreen`.
   - Step 4: Run `heaptrack_print` (`--print-peaks --print-leaks --print-temporary`, top 15 entries per category) on the generated `.zst`/`.gz` trace and print a clean text summary.
4. **Verification:**
   - Run `scripts/profile_memory.sh` against an existing test (e.g., `test_spell_checker`) and confirm readable `ste::*` symbols in `heaptrack_print` and 0 errors in `debug-asan`.
   - If `heaptrack` is unavailable in the environment, report it clearly instead of bypassing or installing packages.

## Files Allowed to Create/Edit
- `CMakePresets.json`
- `CMakeLists.txt`
- `scripts/profile_memory.sh`
- `tests/lsan.supp` *(only if needed for proven external system library leaks)*

## Acceptance Criteria (Definition of Done)
- [ ] `debug-asan` preset enforces `-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined` and passes `ctest`.
- [ ] `profile` preset builds `RelWithDebInfo` (`-O2 -g -fno-omit-frame-pointer`, no sanitizers, unstripped symbols) cleanly.
- [ ] `scripts/profile_memory.sh` runs both phases and outputs top-15 `heaptrack_print` peaks/leaks/temporary summary with readable `ste::*` symbols (or reports missing `heaptrack` cleanly).
- [ ] Build has 0 errors and 0 warnings; all tests pass.
