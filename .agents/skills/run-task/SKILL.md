---
name: run-task
description: "Runs the active task in docs/working/CURRENT_TASK.md end to end (implement, verify, commit, advance the working docs). Use only when the user explicitly invokes /run-task."
---

# run-task

Complete exactly ONE task per invocation, without asking for confirmation, then stop.
`AGENTS.md` is already in context: do not re-read it. Its invariants override this file.
Reply to the user in Brazilian Portuguese. Everything written to the repository stays in English.
Text typed after `/run-task` is optional: treat it as the user's answer to an open decision in `HANDOFF.md`.

## 1. Preflight
1. Read `docs/working/HANDOFF.md` and `docs/working/CURRENT_TASK.md`. Run `git status --porcelain`.
2. If the tree is dirty with any path outside "Files Allowed to Create/Edit" and `docs/working/`, list those paths and stop. Never stash, reset, or delete them.
3. Apply the first matching case:
   - **Status DONE:** report that the roadmap is complete and stop.
   - **Status BLOCKED:** check once whether the recorded blocker still exists (rerun the failing command, or check that the answer or doc change is now there). If it persists, report what you need from the user and stop without editing. If it is gone or the user answered it, record any decision in `CURRENT_TASK.md` and in the matching `docs/living/` file (add that file to the allowed list and include it in the code commit), set Status READY in `HANDOFF.md`, and re-check the remaining cases below.
   - **`git log -n 1 --grep '^Task: <ID>$' --format=%h` returns a hash:** the code is already committed. Run step 3, then go to step 5 using that commit's hash.
   - **Dirty tree (all paths inside "Files Allowed to Create/Edit" or `docs/working/`):** an interrupted run. Resume it.
   - **Otherwise:** continue.

## 2. Implement
- Read strictly according to the 3 tiers listed in `Allowed Reading` in `CURRENT_TASK.md`:
  1. **Read full:** files to edit or whose internal logic is strictly necessary.
  2. **Header only:** `.h` API contracts of consumed dependencies — **do NOT read the corresponding `.cpp`**.
  3. **Targeted search only:** large or aggregator files (`SPEC.md`, `DATA_MODEL.md`, `ARCHITECTURE.md`, `CMakeLists.txt`, `tests/CMakeLists.txt`) — use targeted search (`rg -n` / `grep`, e.g., `grep -A15 '^FR-12 ' docs/living/SPEC.md`) for the exact section, requirement ID, or registration block without reading the full file.
- Edit only the files in `Files Allowed to Create/Edit`. If another file is strictly required, block (see Blocking).
- Follow `docs/living/CONVENTIONS.md`. Every deliverable with testable behavior gets a test.
- Widget tests must run headless: set `QT_QPA_PLATFORM=offscreen` in the test's CTest `ENVIRONMENT` property.
- Never launch the GUI application without a `timeout`. Never run `sudo` or install packages.

## 3. Verify
```bash
clang-format -i <changed .h/.cpp files>   # if any
cmake --preset debug
cmake --build --preset debug
ctest --preset debug --output-on-failure
```
- If `CURRENT_TASK.md` specifies `Milestone review`, also run the `debug-asan` configure, build, and test presets if they exist before committing.
- Required: 0 errors, 0 warnings in project code, all tests passing, every acceptance criterion checked one by one.
- **2-attempt rule:** if the same failure (configure, build, link, or test) survives 2 fix attempts, block.
- Never weaken, skip, or delete a test or a warning flag to get a green result.

## 4. Commit the code
1. `git status --porcelain`: every changed path must be in the allowed list or under `docs/working/`.
2. `git add <explicit paths>` for code, tests, and allowed `docs/living/` files only — **exclude `docs/working/`** (never `git add -A`).
3. Commit with a Conventional Commit subject and the body line `Task: <ID>`:
   `git commit -m "<type>(<scope>): <subject>" -m "Task: <ID>"`
4. Save the hash: `git rev-parse --short HEAD`.

## 5. Advance the working docs
1. In `ROADMAP.md`, check off the finished item. A split item (`M1.3a`) has its own line.
2. Check whether any unchecked items remain in `ROADMAP.md`:
   - **None remain:** overwrite `CURRENT_TASK.md` with `# CURRENT_TASK — Active Task\n\nNo active task.` and overwrite `HANDOFF.md` with `Status: DONE`, `Last green commit` = the hash from step 4, and `Next Task: None (roadmap complete)`. Skip to step 7.
   - **At least one remains:** take the first unchecked item. To plan it, and only now, you may read: `ROADMAP.md`; headings of `ARCHITECTURE.md` and `DATA_MODEL.md` (`grep -n '^#'`) plus only the relevant sections; the relevant `SPEC.md` IDs; `git ls-files src tests scripts CMakeLists.txt CMakePresets.json docs/living/adr` (names only, no `.cpp` contents; read an ADR only if directly relevant to the task). Run a quick file-size check: `wc -l src/*/*.h src/*/*.cpp tests/*.cpp | sort -nr | head -n 15`. If any file violates the refactoring criterion in `docs/living/CONVENTIONS.md` (exceeds ~450–500 lines **and** combines multiple responsibilities with further edits expected in upcoming tasks), insert a dedicated `refactor` subtask into `ROADMAP.md` ahead of the next feature (e.g., extracting `SidebarWidget` or `SessionController`, splitting a `.cpp` by subdomain `ClassName_Subdomain.cpp`, or segmenting `CMakeLists.txt` source lists by layer) and plan that `refactor` subtask first.
3. If the item needs more than 3 production components, split it in `ROADMAP.md` into `a`, `b`, ... items and plan only the first.
4. Overwrite `CURRENT_TASK.md` using the template below. Classify `Allowed Reading` strictly into the 3 tiers (`Read full`, `Header only`, `Targeted search only`), preferring the real `.h` files in `src/` for already-implemented modules instead of re-reading Section 5 of `ARCHITECTURE.md`. If this planned item is a milestone review gate (`Mx.y` at the end of `## M<n>`), include `- **Milestone review:** \`<tag>\`` under Identification.
5. Never invent a product decision (default value, limit, user-visible behavior) that the docs do not define. List it under Open Items in `HANDOFF.md`, set Status BLOCKED, and ask the user in the final report.
6. Overwrite `HANDOFF.md` using the template below, with `Last green commit` = the hash from step 4.
7. Commit the working docs together: `git add docs/working/ROADMAP.md docs/working/CURRENT_TASK.md docs/working/HANDOFF.md` and `git commit -m "chore(handoff): record <hash> as last green commit"`.
8. **Milestone review gate (no automatic milestone tagging):**
   - **NEVER** automatically create an annotated milestone tag (`vX.Y.Z...`) when finishing a feature task under `## M<n>`. Always make a normal step commit and ensure a dedicated final review subtask (`M<n>.<last>`) exists in `ROADMAP.md` before tagging.
   - When executing the milestone review subtask (`Milestone review: <tag>`):
     1. Run the file-size audit (`wc -l src/*/*.h src/*/*.cpp tests/*.cpp | sort -nr | head -n 15`) and schedule any needed `refactor` task in `ROADMAP.md` before the next milestone.
     2. Run the `debug-asan` configure, build, and test presets if they exist (a failure blocks sign-off — report it and stop).
     3. Unless the user has **already explicitly confirmed** in this turn (e.g. via text after `/run-task`) that the milestone tag `<tag>` may be created, **do NOT run `git tag`** — set `Status: BLOCKED` in `HANDOFF.md` with an open item asking the user to perform manual validation/adjustments and confirm creating `<tag>`, then stop.
     4. Only after explicit user confirmation, create the annotated tag (`git tag -a <tag> -m "<milestone>"`), mark the review subtask done, and advance to the next milestone. Keep the current branch.

Never `git push`.

## 6. Report
In a few lines: task completed, both commit hashes, tag (if any), `git status --short`, checks the user must do by hand (visual or GUI behavior that tests cannot prove), open decisions, the next task ID, and a reminder to run `/clear`. Do not start the next task.

## Blocking
Keep the changes uncommitted, do not advance `ROADMAP.md` or `CURRENT_TASK.md`, and write `HANDOFF.md` with Status BLOCKED, the failing command, the exact error (trimmed), what was tried, and what the user must do. Report it and stop.

## Template: CURRENT_TASK.md
```markdown
# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `<ID>`
- **Title:** <title>
- **Milestone review:** `<tag>` *(include only if this is the milestone review gate item in its `## M<n>` section)*

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, <files to edit or requiring full internal context>
- **Header only (API contract — do NOT read `.cpp`):** <real `.h` contracts in `src/` for consumed dependencies, or `None`>
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** <specific `SPEC.md` FR/NFR IDs, `ARCHITECTURE.md` / `DATA_MODEL.md` sections, `CMakeLists.txt` / `tests/CMakeLists.txt` registration blocks>

## Scope and Deliverables
<numbered, concrete deliverables, including tests>

## Files Allowed to Create/Edit
<explicit paths; include CMakeLists.txt and tests/CMakeLists.txt when sources are added,
and docs/living/ARCHITECTURE.md or DATA_MODEL.md when a public contract or the schema changes>

## Acceptance Criteria (Definition of Done)
- [ ] <verifiable behaviors specific to this task>
- [ ] Build has 0 errors and 0 warnings; all tests pass.
```

## Template: HANDOFF.md (25 lines maximum)
```markdown
# HANDOFF — Current Session State

* **Date:** <output of `date +%F`>
* **Status:** READY | BLOCKED | DONE
* **Current milestone:** <milestone>
* **Last green commit:** `<hash>` (`<subject>`)
* **Last completed task:** <ID and one line>

## Build and Test Status
* <build, format, and test results>

## Current Open Items / Blockers
* <None, or details>

## Next Task
* `<ID>`: <title>
```
