# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification

- **ID:** `M1.1`
- **Title:** Implement `SecureBuffer` and `SingleInstanceLock` with Unit Tests
- **Executor:** Antigravity CLI (Helium High)

## Allowed Reading (Strict)

- **Docs:** `docs/living/CONVENTIONS.md` *(search `docs/living/SPEC.md` only for `NFR-15` and `NFR-16` if needed)*
- **Code:** `CMakeLists.txt`, `src/utils/SecureBuffer.h`, `src/utils/Types.h`, `tests/CMakeLists.txt`

## Scope and Deliverables

1. Implement `src/utils/SecureBuffer.cpp` (and add private members to `src/utils/SecureBuffer.h` as needed):
   - Mutable RAII byte buffer for passphrases/keys (NFR-16).
   - Best-effort `mlock()` / `munlock()` on POSIX/Linux (failure must not break construction).
   - Zero memory with `OPENSSL_cleanse()` on `clear()`, overwrite (`assign()`), and destruction.
   - Safe move constructor and move assignment (leaving moved-from object empty).
2. Create `src/app/SingleInstanceLock.h` and `src/app/SingleInstanceLock.cpp`:
   - RAII wrapper around `QLockFile` tied to the canonical path of the target database file (NFR-15).
   - Expose `acquire(const QString& dbPath)` (returning `Result<bool>`), `release()`, `isLocked() const`, and `lockFilePath() const`.
   - Disable copying; support clean release on destruction.
3. Add `src/utils/SecureBuffer.h`, `src/utils/SecureBuffer.cpp`, `src/app/SingleInstanceLock.h`, and `src/app/SingleInstanceLock.cpp` to `STE_CORE_SOURCES` in `CMakeLists.txt` so `ste_core` compiles and links cleanly.
4. Add unit tests (`tests/test_secure_buffer.cpp` and `tests/test_single_instance_lock.cpp`) and register them in `tests/CMakeLists.txt`:
   - `SecureBuffer`: `assign()` / `view()`, `clear()` empties view and wipes storage, overwrite with shorter/longer strings, move semantics.
   - `SingleInstanceLock`: acquire succeeds, second lock on same path fails, `release()` allows re-acquire, destructor unlocks automatically (using `QTemporaryDir`).
5. Run `cmake --build --preset debug` and `ctest --preset debug --output-on-failure` (plus `clang-format -i` if available).

## Files Allowed to Create/Edit

- `src/utils/SecureBuffer.h` *(private members/includes only if required)*
- `src/utils/SecureBuffer.cpp`
- `src/app/SingleInstanceLock.h`
- `src/app/SingleInstanceLock.cpp`
- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `tests/test_secure_buffer.cpp`
- `tests/test_single_instance_lock.cpp`
- `docs/working/HANDOFF.md`
- `docs/working/ROADMAP.md`

## Acceptance Criteria (Definition of Done)

- [ ] `ste_core` and `simple-text-editor` compile with 0 errors and 0 warnings via `cmake --build --preset debug`.
- [ ] All tests pass via `ctest --preset debug --output-on-failure` (`test_smoke`, `test_secure_buffer`, `test_single_instance_lock`).
- [ ] `docs/working/ROADMAP.md` (`M1.1`) checked off and `docs/working/CURRENT_TASK.md` advanced to the next task (`M1.2`).
- [ ] Task changes committed automatically via Conventional Commits (without `git push`).
- [ ] `docs/working/HANDOFF.md` updated (<= 25 lines, English only) with the green commit hash and committed.
- [ ] No changes outside allowed files (plus `docs/working/` workflow updates).
