# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M1.3`
- **Title:** Implement `DatabaseRepository` (Schema v1, Node CRUD, Images/Dedup, FTS5, Trash Retention & Purge) with Unit Tests

## Allowed Reading (Strict)
- **Docs:** `docs/living/CONVENTIONS.md`, `docs/living/ARCHITECTURE.md` (section 5.2), `docs/living/DATA_MODEL.md` (sections 1, 2, 3), `docs/living/adr/0002-sqlcipher-native-c-api.md` *(search `docs/living/SPEC.md` only for `FR-11`, `FR-12`, `FR-20`, `NFR-13` if needed)*
- **Code:** `CMakeLists.txt`, `src/persistence/DatabaseRepository.h`, `src/persistence/SqliteConnection.h`, `src/utils/Types.h`, `src/utils/SecureBuffer.h`, `tests/CMakeLists.txt`

## Scope and Deliverables
1. Implement `src/persistence/DatabaseRepository.cpp` (and add private members/helpers to `src/persistence/DatabaseRepository.h` as needed, preserving the public contract in `ARCHITECTURE.md` section 5.2):
   - `initializeSchema()`: create all v1 tables and indexes (`nodes`, `node_contents`, `node_images`, `node_image_refs`, `nodes_fts` using `unicode61 remove_diacritics 2`, `vault_meta`) and set `PRAGMA user_version = 1;` inside a transaction.
   - Tree & content operations: `loadAllActiveNodes()`, `loadTrashNodes()`, `loadNodeContent(NodeId)`, `createNode(...)`, `saveNodeContent(...)`, `renameNode(...)`, `reparentAndReorderNode(...)` (with cycle prevention so a node cannot become a descendant of itself), `duplicateSubtree(NodeId)` (deep-copying subtree metadata, `node_contents`, `node_image_refs`, and `nodes_fts` entries).
   - Trash & retention (FR-12): `moveToTrash(NodeId, timestampUtc)` (soft-deletes node and entire subtree with matching `deleted_at`, removes them from `nodes_fts`), `restoreFromTrash(NodeId)` (restores node and subtree, promoting to root if original parent is deleted/missing, re-inserts into `nodes_fts`), `deletePermanently(NodeId)` (deletes node/subtree, removes from `nodes_fts`, deletes orphaned `node_images`), and `purgeExpiredTrash(retentionDays, nowUtc)` (permanently deletes expired trash nodes + orphans and returns purged count).
   - Image storage & deduplication (NFR-13): `storeImage(NodeId, EncodedImage, enableDedup)` (reuses existing `image_id` when `enableDedup` is true and `sha256_hash` matches; otherwise inserts new BLOB + `node_image_refs`), `loadImageBlob(ImageId)`, and `syncNodeImageRefs(NodeId, referencedIds)` (replaces node's `node_image_refs` and cleans up orphaned `node_images`).
   - Full-text search (FR-20): `searchFts(query)` querying `nodes_fts` (accent- and case-insensitive, active nodes only, returning `SearchHit` with `nodeId`, `title`, and `snippet`).
   - Use native SQLCipher C API (`sqlite3_prepare_v2` / `sqlite3_bind_*` / `sqlite3_step`) with RAII statement wrappers and transactional atomicity for multi-statement writes.
2. Add `src/persistence/DatabaseRepository.h` and `src/persistence/DatabaseRepository.cpp` to `STE_CORE_SOURCES` in `CMakeLists.txt`.
3. Add unit tests in `tests/test_database_repository.cpp` (using `QTEST_GUILESS_MAIN` and `QTemporaryDir`) and register `test_database_repository` in `tests/CMakeLists.txt`:
   - Schema initialization (`initializeSchema()` is idempotent, `PRAGMA user_version == 1`).
   - Node CRUD: create root/child nodes, load active nodes, save/load content, rename, reparent/reorder (including cycle rejection), and duplicate subtree.
   - FTS5 synchronization: search by title and body (including diacritics/case insensitivity), verify updates on save/rename, verify trashed nodes disappear from search and reappear on restore.
   - Trash lifecycle: soft-delete subtree, list trash, restore (including fallback to root when parent is deleted), permanent delete, and `purgeExpiredTrash()` cutoff behavior.
   - Image storage: store and load WebP BLOB, SHA-256 deduplication on/off, `syncNodeImageRefs()`, and orphan BLOB cleanup on permanent delete/sync.

## Files Allowed to Create/Edit
- `src/persistence/DatabaseRepository.h` *(private members/includes only if required)*
- `src/persistence/DatabaseRepository.cpp`
- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `tests/test_database_repository.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `DatabaseRepository` creates schema v1 cleanly and supports all node CRUD, subtree duplication, reparenting with cycle protection, trash/retention/purge, image deduplication/orphan cleanup, and FTS5 search operations transactionally.
- [ ] All `sqlite3_stmt*` handles are managed via RAII with zero leaks and zero `QtSql`/`QVariant` usage.
- [ ] Build has 0 errors and 0 warnings; all tests pass (`test_smoke`, `test_secure_buffer`, `test_single_instance_lock`, `test_sqlite_connection`, `test_database_repository`).
