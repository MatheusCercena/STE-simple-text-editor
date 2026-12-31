# ADR 0009: Defer Welcome Content Review and Quick-Guide Bundle to Post-`v1.0.0`

* **Status:** Accepted
* **Date:** 2026-12-30
* **Related decisions:** ADR 0008

## Context
During final `M6` scoping for `v1.0.0`, two product and UX backlog items remained open as pending product decisions:
1. Reviewing and finalizing the default welcome note text and starter nodes created on a fresh vault (`src/app/WelcomeContent.cpp`).
2. Evaluating whether to bundle an optional quick-guide `.db` save inside the app data / program directory explaining how to use the application.

Both items were already tracked under `Product & UX Backlog TODOs` in `docs/working/ROADMAP.md`, and implementing them before `v1.0.0` requires product copywriting, layout decisions, and additional verification work. Due to time constraints—following the same rationale as [ADR 0008](0008-defer-portable-packaging.md)—spending release time on these items would unnecessarily delay shipping the native Arch Linux `v1.0.0` build.

## Decision
1. **Defer both items to post-`v1.0.0`:**
   * Reviewing/updating `src/app/WelcomeContent.cpp` starter nodes and text is **not** implemented for `v1.0.0`.
   * Bundling an optional quick-guide `.db` save is **not** implemented for `v1.0.0`.
   * Both remain tracked exclusively under `Product & UX Backlog TODOs` in `docs/working/ROADMAP.md` rather than as blocking `M6` release work.
2. **Keep `M6` focused on final native release delivery:**
   * Remove the `M6.4b` pending-decision entry from `HANDOFF.md` and treat the final native audit/documentation/smoke-check step as `M6.4`.
   * Leave existing `src/app/WelcomeContent.cpp` behavior unchanged for `v1.0.0`.

## Impact on `v1.0.0`
* **Positive:** Eliminates unresolved product decisions from the `v1.0.0` critical path, keeping release verification focused on native Arch Linux correctness, documentation, and packaging.
* **Negative:** Fresh vaults keep the current default welcome content in `v1.0.0`, and no bundled quick-guide `.db` save is shipped with this release.

## Resumption Criteria (Post-`v1.0.0`)
These items may be picked up in a post-`v1.0.0` release once:
1. `v1.0.0` is tagged and validated natively on Arch Linux.
2. Final copy and starter-node structure for `src/app/WelcomeContent.cpp` are defined.
3. A product decision is made on whether to ship a quick-guide `.db` file, where it should live under native XDG paths (and portable mode once ADR 0008 resumes), and how it should be maintained.
