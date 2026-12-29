# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M3.0-refactor`
- **Title:** Split `DatabaseRepository.cpp` by subdomain (`CONVENTIONS.md` §2.1) with zero behavior change

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/persistence/DatabaseRepository.h`, `src/persistence/DatabaseRepository.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/persistence/SqliteConnection.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `CMakeLists.txt` (`STE_PERSISTENCE_SOURCES`)

## Scope and Deliverables
1. Split `src/persistence/DatabaseRepository.cpp` (1449 lines) into cohesive subdomain translation units sharing the unchanged public header `src/persistence/DatabaseRepository.h`:
   - `src/persistence/DatabaseRepository_Internal.h` (internal-only RAII statement/transaction/binding helpers shared across the subdomain `.cpp` files, placed inside `namespace ste::detail` or similar).
   - `src/persistence/DatabaseRepository_Schema.cpp` (`DatabaseRepository` constructor and `initializeSchema()`).
   - `src/persistence/DatabaseRepository_Nodes.cpp` (`loadAllActiveNodes()`, `loadNodeContent()`, `createNode()`, `saveNodeContent()`, `renameNode()`, `reparentAndReorderNode()`, `duplicateSubtree()`).
   - `src/persistence/DatabaseRepository_Trash.cpp` (`loadTrashNodes()`, `moveToTrash()`, `restoreFromTrash()`, `deletePermanently()`, `purgeExpiredTrash()`).
   - `src/persistence/DatabaseRepository_Images.cpp` (`storeImage()`, `loadImageBlob()`, `syncNodeImageRefs()`).
   - `src/persistence/DatabaseRepository_Search.cpp` (`searchFts()`).
2. Remove the monolithic `src/persistence/DatabaseRepository.cpp` and update `STE_PERSISTENCE_SOURCES` in `CMakeLists.txt`.
3. Pure structural refactor — preserve all public signatures in `DatabaseRepository.h`, all SQL statements, PRAGMAs, error messages, and runtime behavior without modifying existing tests.

## Files Allowed to Create/Edit
- `src/persistence/DatabaseRepository.cpp` (delete / replace with subdomain `.cpp` files)
- `src/persistence/DatabaseRepository_Internal.h`
- `src/persistence/DatabaseRepository_Schema.cpp`
- `src/persistence/DatabaseRepository_Nodes.cpp`
- `src/persistence/DatabaseRepository_Trash.cpp`
- `src/persistence/DatabaseRepository_Images.cpp`
- `src/persistence/DatabaseRepository_Search.cpp`
- `CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] `DatabaseRepository.h` public API is unchanged and each subdomain `.cpp` file is cohesive and within the `CONVENTIONS.md` §2.1 target range (~200–450 lines).
- [ ] All existing persistence and integration tests (`test_database_repository`, `test_database_worker`, `test_sidebar_tree`, `test_session_wiring`, etc.) pass with zero behavior regressions.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
