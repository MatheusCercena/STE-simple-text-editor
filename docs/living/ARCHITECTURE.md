# System Architecture

## 1. Architectural Vision and Non-Negotiable Constraints

A 100% offline, locally encrypted hierarchical note editor focused on zero UI latency and minimal CPU, RAM, VRAM, and disk usage on Arch Linux. `v1.0.0` targets native installation only; portable mode is deferred to post-`v1.0.0` (ADR 0008).

**Architectural invariants:**
* **Stack:** C++20, Qt 6 **strictly Qt Widgets** (CPU-first raster rendering via `QPainter`), CMake + Ninja.
* **Forbidden:** Qt Quick/QML, Qt WebEngine, `QtSql`/`QVariant` for database access, heavy libraries (e.g., OpenCV), any network calls or telemetry.
* **Theme:** Fixed dark mode (`#000000`), with no theme switching.
* **Zero UI animations:** All UI transitions must be instant, with Qt global UI effects disabled at bootstrap and `setAnimated(false)` enforced on views and main windows (ADR 0005).
* **Zero UI Thread blocking:** All SQLCipher operations, WebP compression/decoding, backups, and heavy exports run off the main thread.

---

## 2. Layered Architecture and Dependency Flow

Dependencies flow strictly top-down (lower layers never include headers from `src/ui/`):

```text
[ UI (Qt Widgets) ]           src/ui/          -> MainWindow, MainToolbar, SidebarWidget, NoteEditor, Dialogs
        │
        ▼
[ Model / View ]              src/models/      -> NodeTreeModel (QAbstractItemModel), HeadingIndex
        │
        ▼
[ App & Services ]            src/app/         -> SessionController, AppPaths, AppConfig, SingleInstanceLock
                              src/services/    -> ImagePipeline, NoteCache, SpellChecker, PdfExporter, DatabaseExporter
        │
        ▼
[ Persistence ]               src/persistence/ -> DatabaseWorker, DatabaseRepository, SqliteConnection, BackupService
        │
        ▼
[ Utils (cross-cutting) ]     src/utils/       -> SecureBuffer, HtmlSanitizer, Constants
```

### Directory Mapping (`src/`)

| Directory | Responsibility |
| :--- | :--- |
| `src/app/` | Bootstrap, native XDG/INI paths (`AppPaths`, `AppConfig`), `QLockFile`, and session orchestration (`SessionController`). Portable `portable.flag` detection is deferred to post-`v1.0.0` (ADR 0008). |
| `src/ui/` | Visual widgets, single toolbar, sidebar (tree + heading index), rich text editor, and modal dialogs. |
| `src/models/` | Qt model for the in-memory N-ary tree (metadata only) and linear heading index vector (`HeadingIndex`). |
| `src/services/` | Domain rules decoupled from windows: WebP pipeline (`libwebp`), LRU cache, spell checker (`libhunspell`), PDF export, and database packaging. |
| `src/persistence/` | RAII wrapper over SQLCipher's native C API, dedicated Worker Thread, SQL/FTS5 queries, and atomic backups. |
| `src/utils/` | Reusable secure primitives: `SecureBuffer` (`OPENSSL_cleanse`/`mlock`), HTML sanitizer, and typography constants. |

> **Responsibility Extraction Rule:** As cross-cutting capabilities enter the codebase, extract them into their planned architectural classes—such as `SessionController` in `src/app/` for session orchestration, `SidebarWidget` in `src/ui/` for the sidebar subpanel, modal dialogs, sanitizers, and helper parsers—rather than letting `MainWindow` or `NoteEditor` accumulate unrelated responsibilities.

---

## 3. Concurrency and Threading Model

The application operates with exactly **3 execution domains**:

1. **Main Thread (UI Thread):**
   * Exclusively owns Qt widgets, `QTextDocument`, `NodeTreeModel`, input events, and debounce timers.
   * **Mandatory debounces:** incremental search (`150–200 ms`), `HeadingIndex` rebuild (`300 ms`), periodic auto-save (`60,000 ms`).
   * **Dirty tracking:** per-node `isDirty` flag (via `QTextDocument::contentsChanged`) and a structural flag for the tree; the 1-minute timer skips cycles with no changes.
2. **Database Worker Thread (dedicated `QThread` — `DatabaseWorker`):**
   * The only thread allowed to touch the SQLCipher `sqlite3*` handle (single connection kept open for the entire session to avoid re-running the KDF).
   * Producer-Consumer pattern via queued event/slot invocations (`Qt::QueuedConnection`).
   * Executes: open/authentication, tree metadata loading, note and BLOB reads/writes, FTS5 searches, trash purging, `sqlite3_db_release_memory()`, WAL checkpoints, and backups.
3. **CPU Pool (dedicated `QThreadPool` with bounded thread count, e.g., `min(2, idealThreadCount - 1)`):**
   * Used via `QtConcurrent::run` for CPU-intensive work without stalling the UI or database: downscaling (`QImage::scaled`), transparent-background heuristic, `libwebp` compression/decoding, and SHA-256 hashing.

---

## 4. Critical Execution Flows

### 4.1 Database Opening and Lifecycle
1. On startup (outside `--demo`), `MainWindow::initializeStartupVault()` checks the persisted last-used `.db` path. If present on disk, it reopens that vault automatically; otherwise it runs the new-vault wizard (encryption choice -> default `~/.local/share/<app-name>` or custom folder -> seeds `"My first note"` welcome content). `AppPaths` (`M6.1`) unifies native Linux XDG / `QStandardPaths` locations and file-backed INI config (`portable.flag` mode is deferred to post-`v1.0.0` per ADR 0008).
2. `SingleInstanceLock` acquires a `QLockFile` bound to the canonical `.db` file path before opening or prompting for a password.
3. For encrypted `.db` files, `PasswordDialog` reads the passphrase directly into a `SecureBuffer` (RAII + best-effort `mlock`), retrying with an `"Incorrect password"` message if unlocking fails; unencrypted `.db` files open directly via `SqliteConnection::openUnencrypted()`.
4. `DatabaseWorker` opens SQLCipher/SQLite, applies `sqlite3_key` when encrypted (wiping `SecureBuffer` immediately afterward), executes mandatory PRAGMAs, runs `PRAGMA quick_check`, purges expired trash items (> X days), seeds the welcome note when creating a new vault, and returns only tree metadata (`nodes`) to populate `NodeTreeModel`.

### 4.2 Asynchronous Image Insertion and Lazy Loading
* **Insertion:** when pasting/dropping/selecting an image, `NoteEditor` generates a `tempId`, immediately renders the `QImage` from RAM with `width`/`height` in `<img src="db://img/..." width="W" height="H">`, and dispatches a copy to `ImagePipeline` on the `QThreadPool`. After downscaling (max 1280px, no upscaling), applying the white-background heuristic (if alpha + predominantly dark content), WebP compression, and SHA-256 hashing, the BLOB goes to `DatabaseWorker`, which stores/deduplicates it and returns the final `ImageId` for silent replacement in the document.
* **Reading (Lazy Loading):** `NoteDocument::loadResource()` accepts **exclusively** the `db://img/<id>` scheme (blocking `http`, `https`, `file`). When opening a node, it returns lightweight placeholders at exact dimensions (`width`/`height`) to avoid scroll jumps. `NoteEditor` monitors `QScrollBar::valueChanged` and requests from `DatabaseWorker` + `QThreadPool` only images inside the viewport + 1 screen margin, caching decoded images in `QCache<ImageId, QImage>` (30–50 MB cap, cleared on node switch).

### 4.3 Light Hibernation on Minimize (NFR-17)
* On `QEvent::WindowStateChange` (minimized):
  * **Keeps** the SQLCipher connection open and caches in RAM (instant return via Alt+Tab).
  * Triggers an asynchronous flush on `DatabaseWorker` if `isDirty == true`.
  * Pauses the auto-save timer (1 min) and idle tasks.
  * Requests `sqlite3_db_release_memory(db)` on `DatabaseWorker`.
* On window restore: resumes the auto-save timer. Password re-authentication occurs only when closing/reopening the app or via the manual **Lock Session** action.

### 4.4 Safe Shutdown and Backups
* Final awaited flush of pending changes -> `PRAGMA quick_check` -> rotation of up to 2 backups via SQLite Online Backup API writing to `.tmp` followed by atomic `rename()` -> close SQLCipher connection -> release `QLockFile`.

---

## 5. Core Class Contracts and Signatures (`.h` Blueprint)

Root project namespace: `ste` (*Simple Text Editor*). Real headers reside alongside their `.cpp` files in `src/<module>/`.

> **Canonical Source Rule:** Section 5 serves as a design blueprint for modules **not yet implemented**. Once a real header in `src/` has been implemented and verified, that `.h` file becomes the canonical source of truth for its signatures. Stabilized contracts may be pruned from Section 5 at milestone transitions to avoid token duplication and documentation drift.

### 5.1 Common Types (`src/utils/Types.h` & `src/utils/SecureBuffer.h`)

```cpp
namespace ste {

using NodeId = std::int64_t;
using ImageId = std::int64_t;

template <typename T>
struct Result {
    std::optional<T> value;
    QString error;
    bool ok() const noexcept { return value.has_value(); }
};

struct NodeMeta {
    NodeId id = 0;
    std::optional<NodeId> parentId;
    int sortOrder = 0;
    QString title;
    bool isDeleted = false;
    std::int64_t deletedAt = 0;
};

struct NodeContent {
    NodeId nodeId = 0;
    QString html;
    QString plainText;
};

struct HeadingEntry {
    int blockNumber = 0;
    int level = 1; // 1 = H1, 2 = H2, 3 = H3
    QString text;
};

struct EncodedImage {
    QByteArray webpBlob;
    QByteArray sha256;
    int width = 0;
    int height = 0;
};

struct SearchHit {
    NodeId nodeId = 0;
    QString title;
    QString snippet;
};

class SecureBuffer {
public:
    explicit SecureBuffer(std::size_t capacity = 0);
    ~SecureBuffer(); // calls OPENSSL_cleanse() and munlock()
    SecureBuffer(const SecureBuffer&) = delete;
    SecureBuffer& operator=(const SecureBuffer&) = delete;
    SecureBuffer(SecureBuffer&& other) noexcept;
    SecureBuffer& operator=(SecureBuffer&& other) noexcept;

    void assign(std::string_view utf8);
    std::span<const char> view() const noexcept;
    void clear() noexcept;
};

} // namespace ste
```

### 5.2 Persistence Layer (`src/persistence/`)

```cpp
namespace ste {

// RAII wrapper over sqlite3* (SQLCipher C API) — DatabaseWorker thread only
class SqliteConnection {
public:
    SqliteConnection() = default;
    ~SqliteConnection(); // sqlite3_close_v2
    SqliteConnection(const SqliteConnection&) = delete;
    SqliteConnection& operator=(const SqliteConnection&) = delete;

    Result<bool> open(const QString& dbPath, SecureBuffer& passphrase);
    void close() noexcept;
    bool isOpen() const noexcept;
    Result<bool> rekey(SecureBuffer& newPassphrase);
    Result<bool> runQuickCheck();
    Result<bool> runIntegrityCheck();
    Result<bool> checkpointTruncate();
    void releaseMemory() noexcept; // sqlite3_db_release_memory
    sqlite3* raw() const noexcept;
};

// Domain SQL operations (synchronous, executed inside DatabaseWorker thread)
class DatabaseRepository {
public:
    explicit DatabaseRepository(SqliteConnection& conn);

    Result<bool> initializeSchema();
    Result<std::vector<NodeMeta>> loadAllActiveNodes();
    Result<std::vector<NodeMeta>> loadTrashNodes();
    Result<NodeContent> loadNodeContent(NodeId id);

    Result<NodeId> createNode(std::optional<NodeId> parentId, int sortOrder, const QString& title);
    Result<bool> saveNodeContent(NodeId id, const QString& html, const QString& plainText);
    Result<bool> renameNode(NodeId id, const QString& newTitle);
    Result<bool> reparentAndReorderNode(NodeId id, std::optional<NodeId> newParentId, int newOrder);
    Result<NodeId> duplicateSubtree(NodeId rootId);

    Result<bool> moveToTrash(NodeId id, std::int64_t timestampUtc);
    Result<bool> restoreFromTrash(NodeId id);
    Result<bool> deletePermanently(NodeId id); // cleans node_image_refs and orphan BLOBs
    Result<int> purgeExpiredTrash(int retentionDays, std::int64_t nowUtc);

    Result<ImageId> storeImage(NodeId nodeId, const EncodedImage& img, bool enableDedup);
    Result<QByteArray> loadImageBlob(ImageId imageId);
    Result<bool> syncNodeImageRefs(NodeId nodeId, const std::vector<ImageId>& referencedIds);

    Result<std::vector<SearchHit>> searchFts(const QString& query);
};

// QObject moved to a dedicated QThread (async interface for the UI)
class DatabaseWorker : public QObject {
    Q_OBJECT
public:
    explicit DatabaseWorker(QObject* parent = nullptr);

public slots:
    void openDatabase(const QString& path, std::shared_ptr<SecureBuffer> passphrase, int trashRetentionDays);
    void closeDatabase(bool createBackup, int maxBackups, const QString& backupDir);
    void fetchNodeContent(NodeId id);
    void saveNodeContent(NodeId id, const QString& html, const QString& plainText, const std::vector<ImageId>& imageIds);
    void storeImageAsync(NodeId nodeId, int tempToken, const EncodedImage& img, bool dedup);
    void fetchImageBlob(ImageId imageId);
    void searchGlobal(const QString& query);
    void createNode(std::optional<NodeId> parentId, int sortOrder, const QString& title);
    void renameNode(NodeId id, const QString& newTitle);
    void moveNode(NodeId id, std::optional<NodeId> newParentId, int newOrder);
    void duplicateNode(NodeId id);
    void moveToTrash(NodeId id);
    void fetchTrashNodes();
    void restoreFromTrash(NodeId id);
    void deletePermanently(NodeId id);
    void emptyTrash();
    void releaseMemory();

signals:
    void databaseOpened(bool ok, const QString& error, std::vector<NodeMeta> activeNodes);
    void nodeContentLoaded(NodeId id, const NodeContent& content, const QString& error);
    void nodeSaved(NodeId id, bool ok, const QString& error);
    void imageStored(NodeId nodeId, int tempToken, ImageId finalId, const QString& error);
    void imageBlobLoaded(ImageId imageId, const QByteArray& webpBlob);
    void searchResultsReady(const std::vector<SearchHit>& hits);
    void treeNodesUpdated(std::vector<NodeMeta> activeNodes, std::optional<NodeId> focusNodeId);
    void trashNodesLoaded(std::vector<NodeMeta> trashNodes);
    void operationFailed(const QString& operation, const QString& error);
};

class BackupService {
public:
    // Executes SQLite Online Backup API writing to .tmp + atomic rename()
    static Result<QString> createAtomicBackup(SqliteConnection& source, const QString& backupDir,
                                              const QString& baseName, int maxBackups);
};

} // namespace ste
```

### 5.3 Services (`src/services/`)

```cpp
namespace ste {

class ImagePipeline {
public:
    struct Options {
        int maxWidth = 1280;
        int lossyQuality = 80;       // range 78-82 with use_sharp_yuv = 1
        int smallThresholdPx = 600;  // < 600px -> near-lossless/lossless
        int nearLosslessLevel = 60;
    };

    static Result<EncodedImage> processAndEncode(const QImage& input, const Options& opts);
    static Result<EncodedImage> processAndEncode(const QImage& input);
    static Result<QImage> decodeWebP(const QByteArray& webpBlob);
    static bool needsWhiteBackground(const QImage& rgbaImage);
};

class NoteCache {
public:
    explicit NoteCache(std::size_t maxBytes = 15 * 1024 * 1024, std::size_t maxPages = 10);
    std::optional<NodeContent> get(NodeId id);
    void put(const NodeContent& content);
    void invalidate(NodeId id);
    void clear();
};

class SpellChecker : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit SpellChecker(QTextDocument* parent);
    bool loadDictionary(const QString& affPath, const QString& dicPath);
    void setEnabled(bool enabled);
    QStringList suggestions(const QString& word) const;
protected:
    void highlightBlock(const QString& text) override;
};

class PdfExporter {
public:
    // Clones document, converts palette to white background + legible dark text, and exports
    static Result<bool> exportNodeToPdf(const QTextDocument& sourceDoc, const QString& outputPath);
};

class DatabaseExporter {
public:
    // Requires prior wal_checkpoint(TRUNCATE) before copying the .db file
    static Result<bool> exportDatabase(const QString& sourceDbPath, const QString& outputPath);
};

} // namespace ste
```

### 5.4 Models and UI (`src/models/` & `src/ui/`)

```cpp
namespace ste {

class NodeTreeModel : public QAbstractItemModel {
    Q_OBJECT
public:
    explicit NodeTreeModel(QObject* parent = nullptr);
    void resetFromMetadata(std::vector<NodeMeta> nodes);
    NodeId nodeIdForIndex(const QModelIndex& index) const;
    QModelIndex indexForNodeId(NodeId id) const;
    bool wouldCreateCycle(NodeId sourceId, std::optional<NodeId> targetParentId) const;
};

class HeadingIndex {
public:
    void rebuildFromDocument(const QTextDocument& doc);
    const std::vector<HeadingEntry>& entries() const noexcept;
    bool empty() const noexcept;
};

class NoteDocument : public QTextDocument {
    Q_OBJECT
public:
    explicit NoteDocument(QObject* parent = nullptr);
    void setImageCacheLimitBytes(std::size_t bytes);
    void clearImageCache();
    void registerDecodedImage(ImageId id, const QImage& image);
    void registerPendingImage(int tempToken, const QImage& image);

signals:
    void imageRequested(ImageId id);

protected:
    // Strictly accepts db://img/... ; returns exact-size placeholder if not yet decoded
    QVariant loadResource(int type, const QUrl& name) override;
};

class NoteEditor : public QTextEdit {
    Q_OBJECT
public:
    explicit NoteEditor(QWidget* parent = nullptr);
    void setZoomPercent(int percent); // 50..200
    void jumpToBlock(int blockNumber);
    void triggerVisibleImagesLoad();

protected:
    void insertFromMimeData(const QMimeData* source) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
protected:
    void changeEvent(QEvent* event) override; // NFR-17: light hibernation on minimize
    void closeEvent(QCloseEvent* event) override;
};

} // namespace ste
```
