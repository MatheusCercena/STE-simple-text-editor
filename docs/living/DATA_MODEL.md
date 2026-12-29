# Data Model and Persistence (SQLCipher)

## 1. Engine and Session Configuration (Mandatory PRAGMAs)

* **Engine:** SQLCipher 4.x linked against OpenSSL 3.x+ (`libcrypto`) with 4 KB page-level encryption (AES-256-CBC + HMAC-SHA512 with AES-NI hardware acceleration, PBKDF2-HMAC-SHA512 KDF).
* **Single connection:** Kept open on the `DatabaseWorker` thread for the entire session to avoid re-running the KDF.

**Mandatory sequence when opening a connection:**

```sql
-- 1. Key applied via native C API (sqlite3_key / sqlite3_key_v2) with an RAII buffer wiped after use
-- 2. Mandatory PRAGMAs executed immediately after key validation:
PRAGMA page_size = 4096;
PRAGMA journal_mode = WAL;
PRAGMA synchronous = NORMAL;
PRAGMA foreign_keys = ON;
PRAGMA secure_delete = ON;
PRAGMA busy_timeout = 3000;
```

**Integrity validation:**
* Open and close: `PRAGMA quick_check;`
* On demand (Settings menu): `PRAGMA integrity_check;`
* Auto-save (1 min): check the `COMMIT` return code + SQLCipher's native per-page HMAC-SHA512 cryptographic authentication.
* Schema versioning: `PRAGMA user_version = 1;` (future incremental migrations via `user_version`).

---

## 2. SQL Schema (v1)

The schema strictly separates tree metadata, text content, and binary BLOBs to ensure millisecond startup (Lazy Loading).

```sql
-- 1. N-ary tree metadata (loaded on open)
CREATE TABLE IF NOT EXISTS nodes (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    parent_id   INTEGER NULL REFERENCES nodes(id) ON DELETE CASCADE,
    sort_order  INTEGER NOT NULL DEFAULT 0,
    title       TEXT    NOT NULL,
    is_deleted  INTEGER NOT NULL DEFAULT 0 CHECK (is_deleted IN (0, 1)),
    deleted_at  INTEGER NULL,      -- Unix epoch UTC (seconds) when is_deleted = 1
    created_at  INTEGER NOT NULL,  -- Unix epoch UTC
    updated_at  INTEGER NOT NULL   -- Unix epoch UTC
);

CREATE INDEX IF NOT EXISTS idx_nodes_parent_order
    ON nodes(parent_id, sort_order)
    WHERE is_deleted = 0;

CREATE INDEX IF NOT EXISTS idx_nodes_trash
    ON nodes(is_deleted, deleted_at)
    WHERE is_deleted = 1;

-- 2. Node text content (loaded on demand when opening the node)
CREATE TABLE IF NOT EXISTS node_contents (
    node_id       INTEGER PRIMARY KEY REFERENCES nodes(id) ON DELETE CASCADE,
    content_html  TEXT NOT NULL DEFAULT '',
    content_plain TEXT NOT NULL DEFAULT ''
);

-- 3. WebP-optimized images (single stored version; NFR-14)
CREATE TABLE IF NOT EXISTS node_images (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    sha256_hash BLOB    NULL,      -- Raw 32 bytes; used for deduplication when enabled
    webp_blob   BLOB    NOT NULL,
    width       INTEGER NOT NULL CHECK (width > 0),
    height      INTEGER NOT NULL CHECK (height > 0),
    byte_size   INTEGER NOT NULL CHECK (byte_size > 0),
    created_at  INTEGER NOT NULL
);

-- Non-unique index allows toggling deduplication (NFR-13) without violating constraints
CREATE INDEX IF NOT EXISTS idx_node_images_hash
    ON node_images(sha256_hash)
    WHERE sha256_hash IS NOT NULL;

-- 4. N:N reference table between nodes and images (supports deduplication and orphan collection)
CREATE TABLE IF NOT EXISTS node_image_refs (
    node_id   INTEGER NOT NULL REFERENCES nodes(id) ON DELETE CASCADE,
    image_id  INTEGER NOT NULL REFERENCES node_images(id) ON DELETE CASCADE,
    PRIMARY KEY (node_id, image_id)
);

CREATE INDEX IF NOT EXISTS idx_node_image_refs_image
    ON node_image_refs(image_id);

-- 5. Full-Text Search (FTS5) synchronized with active nodes (title + content_plain)
-- rowid directly mirrors nodes.id
CREATE VIRTUAL TABLE IF NOT EXISTS nodes_fts USING fts5(
    title,
    content_plain,
    tokenize = 'unicode61 remove_diacritics 2'
);

-- 6. Vault metadata (optional per-.db-file attributes)
CREATE TABLE IF NOT EXISTS vault_meta (
    key   TEXT PRIMARY KEY,
    value TEXT NOT NULL
);
```

---

## 3. Consistency Rules and Data Lifecycle

### 3.1 FTS5 Synchronization
* The `nodes_fts` table indexes only **active nodes** (`is_deleted = 0`), using `rowid = nodes.id`.
* `DatabaseRepository` updates `nodes_fts` **within the same SQL transaction** for: creating a node, saving content, renaming, moving to trash (removes from FTS), restoring from trash (re-inserts into FTS), and permanently deleting.
* The `unicode61 remove_diacritics 2` tokenizer enables accent- and case-insensitive searches without loading HTML into RAM.

### 3.2 Deduplication and Orphan Image Collection
* When deduplication (NFR-13) is enabled: before inserting into `node_images`, query `SELECT id FROM node_images WHERE sha256_hash = ? LIMIT 1`. If found, only record `(node_id, image_id)` in `node_image_refs`.
* When saving a node, `DatabaseRepository` extracts the `ImageId` values present in `<img src="db://img/ID">` tags of the saved HTML and synchronizes `node_image_refs` for that `node_id`.
* When permanently deleting a node (or emptying/purging the trash), after `DELETE FROM nodes`, clean up unreferenced BLOBs:
  ```sql
  DELETE FROM node_images
  WHERE id NOT IN (SELECT DISTINCT image_id FROM node_image_refs);
  ```
* `PRAGMA secure_delete = ON` ensures freed pages are overwritten with zeros in the database file.

### 3.3 Trash and Retention (FR-12)
* **Delete (soft):** marks the root node and its entire subtree with `is_deleted = 1` and the same `deleted_at = nowUtc` (ensuring consistency if the parent node is deleted).
* **Restore:** restores the node (and subtree); if the original `parent_id` is also deleted or missing, moves the restored node to the root (`parent_id = NULL`).
* **Auto-purge:** runs once when opening the database for records where `is_deleted = 1 AND deleted_at <= (nowUtc - retentionDays * 86400)`.

---

## 4. RAM Cache and Backup Policies

| Resource | Structure | Hard Cap | Cleanup Policy |
| :--- | :--- | :--- | :--- |
| **Node tree** | `NodeTreeModel` (N-ary tree of `NodeMeta`) | Metadata only (no text/BLOB) | Reloaded only when opening/switching `.db` files. |
| **Page cache** | `NoteCache` (LRU: `std::list` + `std::unordered_map`) | Max **10 pages** or **15 MB** (whichever is reached first) | LRU eviction; invalidated on edit/delete; cleared on session lock or database close. |
| **Image cache** | `QCache<ImageId, QImage>` in `NoteDocument` | Configurable **30–50 MB** (cost = `image.sizeInBytes()`) | Fully cleared when switching nodes (NFR-12); images outside the viewport + margin are unloaded on long notes. |
| **SQLite pager** | Internal SQLite buffer | SQLite default | `sqlite3_db_release_memory()` when minimizing the window (NFR-17). |

### Automatic Backup Policy (FR-26 / NFR-19)
* Triggered on application close (maximum of **2 rotated copies**: `*.bak1.db`, `*.bak2.db`).
* Uses the **SQLite Online Backup API** (`sqlite3_backup_init` / `sqlite3_backup_step` / `sqlite3_backup_finish`), producing a consistent encrypted copy even in WAL mode.
* Always writes to `<destination>.tmp` + `fsync` and promotes via atomic `rename()` after full success, preventing power failures from corrupting the previous backup.
