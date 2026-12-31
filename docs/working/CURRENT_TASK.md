# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M6.5`
- **Title:** Milestone M6 review (`v1.0.0` native Arch Linux release)
- **Milestone review:** `v1.0.0`

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `docs/working/ROADMAP.md`
- **Header only (API contract — do NOT read `.cpp`):** `packaging/arch/PKGBUILD`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`NFR-22` minor wording review: Google Benchmark vs. `tests/bench_performance.cpp`), `CMakePresets.json` (`debug-asan` preset)

## Scope and Deliverables
1. **File-size audit:** Run `wc -l src/*/*.h src/*/*.cpp tests/*.cpp | sort -nr | head -n 15` and note any candidate refactoring tasks for post-`v1.0.0` (`v1.1.0+`) without delaying `v1.0.0` unless a defect is found.
2. **Sanitizer & release verification:** Configure, build, and run `debug-asan` (`cmake --preset debug-asan`, `cmake --build --preset debug-asan`, `ctest --preset debug-asan --output-on-failure`) plus confirm `release` and `makepkg` package readiness.
3. **Human validation & tag gate (no automatic tagging):**
   - Check whether the user has explicitly confirmed creating annotated tag `v1.0.0` (e.g., via text after `/run-task`).
   - If **not** yet confirmed, do **not** run `git tag`: set `Status: BLOCKED` in `HANDOFF.md` with an open item requesting manual GUI/package validation (and optional `radeontop` VRAM check) plus explicit confirmation to create `v1.0.0`, then stop.
   - Only **after** explicit user confirmation, run `git tag -a v1.0.0 -m "v1.0.0: native Arch Linux release"`, check off `M6.5` in `ROADMAP.md`, and advance `HANDOFF.md` to `DONE` (with `M6.3` deferred post-`v1.0.0`).

## Files Allowed to Create/Edit
- `docs/living/SPEC.md` *(only if the user approves aligning `NFR-22` wording from Google Benchmark to `tests/bench_performance.cpp`)*

## Acceptance Criteria (Definition of Done)
- [ ] File-size audit recorded and any post-`v1.0.0` refactor candidates noted.
- [ ] `debug-asan` build and full sequential `ctest` pass with 0 errors and 0 sanitizer findings.
- [ ] Explicit user confirmation received before creating annotated tag `v1.0.0` (no automatic tagging).
