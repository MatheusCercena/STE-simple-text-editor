# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification

- **ID:** `M0.4` *(pending human commit & tag; next coding task is `M1.1`)*
- **Title:** Finalize M0 Baseline (`v0.0.1-setup`)
- **Executor:** Human review + Antigravity CLI (Helium High)

## Allowed Reading (Strict)

- **Docs:** `docs/working/HANDOFF.md`, `docs/working/ROADMAP.md`
- **Code:** *(none)*

## Scope and Deliverables

1. Review `git status` and `git diff` for all M0 deliverables (`M0.1`, `M0.2`, `M0.3`, and `tests/test_smoke.cpp`).
2. Decide whether to rename/remove `.pré-codificacao.txt`.
3. Create the initial clean commit and annotated tag `v0.0.1-setup`.
4. Replace this file with `M1.1` (`SecureBuffer` and `SingleInstanceLock` with unit tests) and run `/clear`.

## Files Allowed to Create/Edit

- `docs/working/HANDOFF.md`
- `docs/working/ROADMAP.md`

## Acceptance Criteria (Definition of Done)

- [x] `cmake --preset debug` configures cleanly with zero errors.
- [x] Compiles without errors or warnings via `cmake --build --preset debug`.
- [x] All smoke tests pass via `ctest --preset debug --output-on-failure`.
- [x] Base headers in `src/utils/`, `src/persistence/`, `src/services/`, `src/models/`, and `src/ui/` syntax-check cleanly with C++20 strict flags.
- [ ] Initial commit reviewed/created by human and tagged `v0.0.1-setup`.
