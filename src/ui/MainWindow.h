#pragma once

#include "utils/Types.h"

#include <QColor>
#include <QMainWindow>
#include <QMetaObject>
#include <QModelIndex>
#include <QPointer>
#include <QString>

#include <functional>
#include <list>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

class QAction;
class QByteArray;
class QCloseEvent;
class QEvent;
class QImage;
class QMenu;
class QResizeEvent;
class QShortcut;
class QShowEvent;
class QSplitter;
class QTimer;
class QToolButton;
class QTreeView;
class QWidget;

namespace ste {

class DatabaseWorker;
class MainToolbar;
class NodeTreeModel;
class NoteDocument;
class NoteEditor;
class SessionController;
class SidebarWidget;
class TrashDialog;
enum class SearchScope;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    using ConfirmationCallback =
        std::function<bool(const QString& title, const QString& message, bool isDestructive)>;
    using ColorPickerCallback =
        std::function<QColor(const QColor& initialColor, const QString& title)>;
    using MissingDictionaryCallback = std::function<void()>;
    using SaveFileCallback = std::function<QString(
        const QString& title, const QString& defaultFileName, const QString& filter)>;

    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    MainToolbar* mainToolbar() const noexcept;
    QToolButton* toolbarRevealButton() const noexcept;
    QToolButton* sidebarToggleButton() const noexcept;
    QSplitter* sidebarSplitter() const noexcept;
    QWidget* headingIndexContainer() const noexcept;
    NodeTreeModel* nodeTreeModel() const noexcept;
    QTreeView* sidebarTreeView() const noexcept;
    NoteEditor* noteEditor() const noexcept;
    SessionController* sessionController() const noexcept;
    QAction* openTrashAction() const noexcept;
    TrashDialog* trashDialog() const noexcept;
    bool isToolbarPinned() const noexcept;
    bool isSidebarVisible() const noexcept;

    void bindDatabaseWorker(DatabaseWorker* worker);
    void setConfirmationCallback(ConfirmationCallback callback);
    void setColorPickerCallback(ColorPickerCallback callback);
    void setMissingDictionaryCallback(MissingDictionaryCallback callback);
    void setSaveFileCallback(SaveFileCallback callback);
    void setSpellMinimizeUnloadDelayMs(int ms);
    std::unique_ptr<QMenu> createSidebarContextMenu(const QModelIndex& index);

public slots:
    void setToolbarPinned(bool pinned);
    void setSidebarVisible(bool visible);
    void expandAllNodes();
    void collapseAllNodes();
    void openTrashDialog();

signals:
    void addSiblingRequested(ste::NodeId referenceNodeId);
    void addChildRequested(ste::NodeId parentNodeId);
    void renameNodeRequested(ste::NodeId id, const QString& newTitle);
    void duplicateNodeRequested(ste::NodeId id);
    void moveNodeRequested(ste::NodeId sourceId, std::optional<ste::NodeId> targetParentId,
                           int targetRow);
    void moveToTrashRequested(ste::NodeId id);
    void deletePermanentlyRequested(ste::NodeId id);
    void pdfExportCompleted(bool ok, const QString& outputPath, const QString& error);
    void databaseExportCompleted(bool ok, const QString& outputPath, const QString& error);
    void databaseErrorOccurred(const QString& operation, const QString& error);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override; // NFR-17: light hibernation on minimize
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    enum class ImageActionKind {
        Zoom,
        Edit,
    };

    struct PendingImageAction {
        ImageActionKind kind = ImageActionKind::Zoom;
        int docPosition = -1;
        ImageId imageId = 0;
        QPointer<NoteDocument> document;
    };

    QColor pickColor(const QColor& initialColor, const QString& title);
    void notifyMissingSpellDictionary();
    void wireToolbarToEditor();
    void wireSessionController();
    void handleExportPdfRequested();
    void handleExportDatabaseRequested();
    void applyNoteContent(NodeId id, const NodeContent& content);
    void clearEditorContent();
    void clearCachedDocuments();
    void removeCachedDocument(NodeId id);
    void handleNodeInvalidated(NodeId id);
    void updateRevealButtonGeometry();
    void updateSidebarToggleGeometry();
    void updateSidebarToggleIcon();
    void updateSidebarToggleHover(const QPoint& globalPos);
    void updateSidebarAutoHide(int windowWidth);
    void handleWorkerOperationFailed(const QString& operation, const QString& error);
    void handleImageActionRequest(ImageActionKind kind, int docPosition, ImageId imageId);
    void handleImageBlobLoadedForAction(ImageId imageId, const QByteArray& webpBlob);
    void openImageZoomDialog(const QImage& image);
    void openImageCropDialog(int docPosition, const QImage& image);
    void handleSearchQueryChanged(const QString& query, SearchScope scope);
    void handleSearchNextRequested();
    void handleSearchPreviousRequested();
    void handleSearchJumpToMatch(int zeroBasedIndex);
    void handleEditorSearchMatchFocusChanged(int matchIndex);
    void handleSearchCleared();
    void handleGlobalSearchResults(const std::vector<SearchHit>& hits);
    void navigateToGlobalSearchHit(int hitIndex, int targetInNodeIndex);
    void applyActiveSearchToCurrentDocument(NodeId loadedNodeId);
    void updateCurrentNodeSearchStatus(int bodyMatchCount);
    void updateGlobalSearchStatus();

    struct CachedNodeDocument {
        std::unique_ptr<NoteDocument> document;
        std::list<NodeId>::iterator lruIt;
    };

    static constexpr std::size_t kMaxCachedDocuments = 10;
    static constexpr int kMinimizeSpellUnloadDelayMs = 10'000;

    MainToolbar* m_mainToolbar = nullptr;
    QToolButton* m_toolbarRevealButton = nullptr;
    QToolButton* m_sidebarToggleButton = nullptr;
    QSplitter* m_splitter = nullptr;
    SidebarWidget* m_sidebarWidget = nullptr;
    NoteEditor* m_noteEditor = nullptr;
    TrashDialog* m_trashDialog = nullptr;
    SessionController* m_sessionController = nullptr;
    QPointer<DatabaseWorker> m_databaseWorker;
    std::vector<QMetaObject::Connection> m_workerConnections;
    std::list<NodeId> m_documentLruOrder;
    std::unordered_map<NodeId, CachedNodeDocument> m_nodeDocuments;
    std::optional<PendingImageAction> m_pendingImageAction;
    QShortcut* m_findShortcut = nullptr;
    QShortcut* m_findF3Shortcut = nullptr;
    QShortcut* m_findPrevShortcut = nullptr;
    QTimer* m_spellMinimizeUnloadTimer = nullptr;
    QString m_activeSearchQuery;
    SearchScope m_activeSearchScope{};
    std::vector<SearchHit> m_globalSearchHits;
    int m_currentGlobalHitIndex = -1;
    std::optional<NodeId> m_pendingSearchTargetNodeId;
    int m_pendingTargetInNodeIndex = 0;
    ColorPickerCallback m_colorPickerCallback;
    MissingDictionaryCallback m_missingDictionaryCallback;
    SaveFileCallback m_saveFileCallback;
    QMetaObject::Connection m_exportResultConnection;
    int m_lastSidebarWidth = 260;
    bool m_toolbarPinned = true;
    bool m_sidebarVisible = true;
    bool m_loadingNoteContent = false;
};

} // namespace ste
