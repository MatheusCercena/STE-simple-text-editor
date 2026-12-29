# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
* **ID:** `M0.1` *(replace on each task)*
* **Title:** *(e.g., Configure CMakeLists.txt, CMakePresets.json, and style files)*
* **Executor:** Antigravity CLI (Helium High)

## Allowed Reading (Strict)
* **Docs:** `docs/living/CONVENTIONS.md` *(list only the required files/sections)*
* **Code:** *(list only the 1–3 relevant files)*

## Scope and Deliverables
1. *(Describe objective step 1)*
2. *(Describe objective step 2)*

## Files Allowed to Create/Edit
* `...`
* `...`

## Acceptance Criteria (Definition of Done)
* [ ] Compiles without critical errors/warnings via `cmake --build --preset debug`.
* [ ] All tests pass via `ctest --preset debug --output-on-failure`.
* [ ] `docs/working/HANDOFF.md` updated (<= 25 lines).
* [ ] Corresponding checkbox checked in `docs/working/ROADMAP.md`.
* [ ] No changes outside the allowed files.
