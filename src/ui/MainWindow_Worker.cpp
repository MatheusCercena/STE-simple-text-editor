#include "app/SessionController.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseWorker.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteEditor.h"
#include "ui/SettingsDialog.h"
#include "ui/SidebarWidget.h"
#include "ui/TrashDialog.h"

#include <QMenu>
#include <QMetaObject>
#include <QModelIndex>
#include <QObject>
#include <QString>
#include <QTreeView>

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace ste {

void MainWindow::bindDatabaseWorker(DatabaseWorker* worker) {
    if (m_databaseWorker == worker) {
        return;
    }

    const bool hadWorker = (m_databaseWorker != nullptr);
    for (const QMetaObject::Connection& conn : m_workerConnections) {
        QObject::disconnect(conn);
    }
    m_workerConnections.clear();
    if (m_exportResultConnection) {
        QObject::disconnect(m_exportResultConnection);
    }

    if (m_sessionController != nullptr) {
        m_sessionController->clearSession();
    }
    clearCachedDocuments();
    m_globalSearchHits.clear();
    m_globalSearchHits.shrink_to_fit();
    m_currentGlobalHitIndex = -1;
    m_pendingSearchTargetNodeId.reset();
    m_pendingTargetInNodeIndex = 0;
    m_vaultLock.reset();
    m_pendingVaultLock.reset();
    m_pendingOpenDbPath.reset();
    m_activeDbPath.clear();
    m_hasOpenDatabase = false;
    m_activeDbEncrypted = false;
    m_pendingOpenIsEncrypted = false;
    m_pendingOpenAllowPasswordRetry = false;
    updateWindowTitle();
    if (m_sidebarWidget != nullptr) {
        m_sidebarWidget->clearNodeClipboard();
    }
    if (hadWorker) {
        clearEditorContent();
    }
    if (m_settingsDialog != nullptr) {
        m_settingsDialog->setDatabaseState(false, false, QString{});
    }

    m_databaseWorker = worker;
    if (worker == nullptr) {
        return;
    }

    m_workerConnections.push_back(
        connect(this, &MainWindow::addSiblingRequested, this, [this](NodeId referenceNodeId) {
            if (!m_databaseWorker) {
                return;
            }
            NodeTreeModel* model = nodeTreeModel();
            const QModelIndex refIdx = model->indexForNodeId(referenceNodeId);
            std::optional<NodeId> parentId;
            int sortOrder = 0;
            if (refIdx.isValid()) {
                const QModelIndex parentIdx = model->parent(refIdx);
                if (parentIdx.isValid()) {
                    parentId = model->nodeIdForIndex(parentIdx);
                }
                sortOrder = refIdx.row() + 1;
            } else {
                sortOrder = model->rowCount();
            }

            DatabaseWorker* target = m_databaseWorker.data();
            const QString title = QStringLiteral("New Note");
            QMetaObject::invokeMethod(
                target,
                [target, parentId, sortOrder, title]() {
                    target->createNode(parentId, sortOrder, title);
                },
                Qt::QueuedConnection);
        }));

    m_workerConnections.push_back(
        connect(this, &MainWindow::addChildRequested, this, [this](NodeId parentNodeId) {
            if (!m_databaseWorker) {
                return;
            }
            NodeTreeModel* model = nodeTreeModel();
            const QModelIndex parentIdx = model->indexForNodeId(parentNodeId);
            const int sortOrder = parentIdx.isValid() ? model->rowCount(parentIdx) : 0;

            DatabaseWorker* target = m_databaseWorker.data();
            const QString title = QStringLiteral("New Note");
            QMetaObject::invokeMethod(
                target,
                [target, parentNodeId, sortOrder, title]() {
                    target->createNode(parentNodeId, sortOrder, title);
                },
                Qt::QueuedConnection);
        }));

    m_workerConnections.push_back(connect(this, &MainWindow::renameNodeRequested, worker,
                                          &DatabaseWorker::renameNode, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::duplicateNodeRequested, worker,
                                          &DatabaseWorker::duplicateNode, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::copyNodeToParentRequested, worker,
                                          &DatabaseWorker::copyNodeToParent, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::moveNodeRequested, worker,
                                          &DatabaseWorker::moveNode, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::moveToTrashRequested, worker,
                                          &DatabaseWorker::moveToTrash, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::deletePermanentlyRequested, worker,
                                          &DatabaseWorker::deletePermanently,
                                          Qt::QueuedConnection));

    m_workerConnections.push_back(connect(worker, &DatabaseWorker::databaseOpened, this,
                                          &MainWindow::handleDatabaseOpened, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(worker, &DatabaseWorker::databaseRekeyed, this,
                                          &MainWindow::handleDatabaseRekeyed,
                                          Qt::QueuedConnection));
    m_workerConnections.push_back(connect(worker, &DatabaseWorker::treeNodesUpdated,
                                          m_sidebarWidget, &SidebarWidget::applyTreeNodesUpdate,
                                          Qt::QueuedConnection));
    m_workerConnections.push_back(connect(
        worker, &DatabaseWorker::trashNodesLoaded, this,
        [this](std::vector<NodeMeta> trashNodes) {
            if (m_trashDialog != nullptr) {
                m_trashDialog->setTrashNodes(trashNodes);
            }
        },
        Qt::QueuedConnection));
    m_workerConnections.push_back(connect(worker, &DatabaseWorker::operationFailed, this,
                                          &MainWindow::handleWorkerOperationFailed,
                                          Qt::QueuedConnection));
    m_workerConnections.push_back(connect(worker, &DatabaseWorker::imageBlobLoaded, this,
                                          &MainWindow::handleImageBlobLoadedForAction,
                                          Qt::QueuedConnection));
    m_workerConnections.push_back(connect(worker, &DatabaseWorker::searchResultsReady, this,
                                          &MainWindow::handleGlobalSearchResults,
                                          Qt::QueuedConnection));

    if (m_sessionController != nullptr) {
        m_workerConnections.push_back(
            connect(m_sessionController, &SessionController::requestFetchNodeContent, worker,
                    &DatabaseWorker::fetchNodeContent, Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(m_sessionController, &SessionController::requestSaveNodeContent, worker,
                    &DatabaseWorker::saveNodeContent, Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(m_sessionController, &SessionController::requestStoreImage, worker,
                    &DatabaseWorker::storeImageAsync, Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(m_sessionController, &SessionController::requestFetchImageBlob, worker,
                    &DatabaseWorker::fetchImageBlob, Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(m_sessionController, &SessionController::requestReleaseMemory, worker,
                    &DatabaseWorker::releaseMemory, Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(worker, &DatabaseWorker::nodeContentLoaded, m_sessionController,
                    &SessionController::onNodeContentLoaded, Qt::QueuedConnection));
        m_workerConnections.push_back(connect(worker, &DatabaseWorker::nodeSaved,
                                              m_sessionController, &SessionController::onNodeSaved,
                                              Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(worker, &DatabaseWorker::imageStored, m_sessionController,
                    &SessionController::onImageStored, Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(worker, &DatabaseWorker::imageBlobLoaded, m_sessionController,
                    &SessionController::onImageBlobLoaded, Qt::QueuedConnection));
        m_sessionController->startSession();
    }
}

void MainWindow::setConfirmationCallback(ConfirmationCallback callback) {
    if (m_sidebarWidget != nullptr) {
        m_sidebarWidget->setConfirmationCallback(std::move(callback));
    }
}

std::unique_ptr<QMenu> MainWindow::createSidebarContextMenu(const QModelIndex& index) {
    return m_sidebarWidget != nullptr ? m_sidebarWidget->createContextMenu(index) : nullptr;
}

void MainWindow::expandAllNodes() {
    if (m_sidebarWidget != nullptr) {
        m_sidebarWidget->expandAllNodes();
    }
}

void MainWindow::collapseAllNodes() {
    if (m_sidebarWidget != nullptr) {
        m_sidebarWidget->collapseAllNodes();
    }
}

void MainWindow::openTrashDialog() {
    if (m_trashDialog == nullptr) {
        m_trashDialog = new TrashDialog(this);
        m_trashDialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_trashDialog, &TrashDialog::restoreRequested, this, [this](NodeId id) {
            if (!m_databaseWorker) {
                return;
            }
            DatabaseWorker* target = m_databaseWorker.data();
            QMetaObject::invokeMethod(
                target, [target, id]() { target->restoreFromTrash(id); }, Qt::QueuedConnection);
        });
        connect(m_trashDialog, &TrashDialog::deletePermanentlyRequested, this, [this](NodeId id) {
            handleNodeInvalidated(id);
            if (!m_databaseWorker) {
                return;
            }
            DatabaseWorker* target = m_databaseWorker.data();
            QMetaObject::invokeMethod(
                target, [target, id]() { target->deletePermanently(id); }, Qt::QueuedConnection);
        });
        connect(m_trashDialog, &TrashDialog::emptyTrashRequested, this, [this]() {
            if (!m_databaseWorker) {
                return;
            }
            DatabaseWorker* target = m_databaseWorker.data();
            QMetaObject::invokeMethod(target, &DatabaseWorker::emptyTrash, Qt::QueuedConnection);
        });
    }

    m_trashDialog->show();
    m_trashDialog->raise();
    m_trashDialog->activateWindow();

    if (m_databaseWorker) {
        QMetaObject::invokeMethod(m_databaseWorker.data(), &DatabaseWorker::fetchTrashNodes,
                                  Qt::QueuedConnection);
    }
}

void MainWindow::handleWorkerOperationFailed(const QString& operation, const QString& error) {
    if (m_trashDialog != nullptr && m_trashDialog->isVisible()) {
        m_trashDialog->setErrorMessage(QStringLiteral("%1: %2").arg(operation, error));
    }
    emit databaseErrorOccurred(operation, error);
}

void MainWindow::handleSearchQueryChanged(const QString& query, SearchScope scope) {
    m_activeSearchQuery = query;
    m_activeSearchScope = scope;
    m_globalSearchHits.clear();
    m_currentGlobalHitIndex = -1;
    m_pendingSearchTargetNodeId.reset();
    m_pendingTargetInNodeIndex = 0;

    if (query.isEmpty()) {
        m_globalSearchHits.shrink_to_fit();
        if (m_noteEditor != nullptr) {
            m_noteEditor->clearSearchHighlights();
        }
        return;
    }

    if (scope == SearchScope::CurrentNode) {
        const int bodyMatches = (m_noteEditor != nullptr) ? m_noteEditor->setSearchQuery(query) : 0;
        updateCurrentNodeSearchStatus(bodyMatches);
        return;
    }

    if (!m_databaseWorker) {
        if (m_noteEditor != nullptr) {
            m_noteEditor->clearSearchHighlights();
        }
        if (m_mainToolbar != nullptr) {
            m_mainToolbar->setSearchMatchStatus(-1, 0);
        }
        return;
    }

    DatabaseWorker* target = m_databaseWorker.data();
    QMetaObject::invokeMethod(
        target, [target, query]() { target->searchGlobal(query); }, Qt::QueuedConnection);
}

void MainWindow::handleSearchNextRequested() {
    if (m_activeSearchQuery.isEmpty() || m_noteEditor == nullptr) {
        return;
    }

    if (m_activeSearchScope == SearchScope::CurrentNode) {
        if (m_noteEditor->searchMatchCount() > 0) {
            m_noteEditor->nextSearchMatch();
            updateCurrentNodeSearchStatus(m_noteEditor->searchMatchCount());
        }
        return;
    }

    if (m_globalSearchHits.empty()) {
        return;
    }

    const int hitCount = static_cast<int>(m_globalSearchHits.size());
    if (m_currentGlobalHitIndex < 0 || m_currentGlobalHitIndex >= hitCount) {
        navigateToGlobalSearchHit(0, 0);
        return;
    }

    const NodeId currentHitNodeId =
        m_globalSearchHits[static_cast<std::size_t>(m_currentGlobalHitIndex)].nodeId;
    const bool onCurrentHitNode =
        (m_sessionController != nullptr && m_sessionController->activeNodeId() == currentHitNodeId);
    if (onCurrentHitNode && m_noteEditor->searchMatchCount() > 0 &&
        m_noteEditor->currentSearchMatchIndex() + 1 < m_noteEditor->searchMatchCount()) {
        m_noteEditor->nextSearchMatch();
        updateGlobalSearchStatus();
        return;
    }

    const int nextHitIndex = (m_currentGlobalHitIndex + 1) % hitCount;
    if (nextHitIndex == m_currentGlobalHitIndex && m_noteEditor->searchMatchCount() > 0) {
        m_noteEditor->nextSearchMatch();
        updateGlobalSearchStatus();
        return;
    }
    navigateToGlobalSearchHit(nextHitIndex, 0);
}

void MainWindow::handleSearchPreviousRequested() {
    if (m_activeSearchQuery.isEmpty() || m_noteEditor == nullptr) {
        return;
    }

    if (m_activeSearchScope == SearchScope::CurrentNode) {
        if (m_noteEditor->searchMatchCount() > 0) {
            m_noteEditor->previousSearchMatch();
            updateCurrentNodeSearchStatus(m_noteEditor->searchMatchCount());
        }
        return;
    }

    if (m_globalSearchHits.empty()) {
        return;
    }

    const int hitCount = static_cast<int>(m_globalSearchHits.size());
    if (m_currentGlobalHitIndex < 0 || m_currentGlobalHitIndex >= hitCount) {
        navigateToGlobalSearchHit(hitCount - 1, -1);
        return;
    }

    const NodeId currentHitNodeId =
        m_globalSearchHits[static_cast<std::size_t>(m_currentGlobalHitIndex)].nodeId;
    const bool onCurrentHitNode =
        (m_sessionController != nullptr && m_sessionController->activeNodeId() == currentHitNodeId);
    if (onCurrentHitNode && m_noteEditor->searchMatchCount() > 0 &&
        m_noteEditor->currentSearchMatchIndex() > 0) {
        m_noteEditor->previousSearchMatch();
        updateGlobalSearchStatus();
        return;
    }

    const int prevHitIndex = (m_currentGlobalHitIndex - 1 + hitCount) % hitCount;
    if (prevHitIndex == m_currentGlobalHitIndex && m_noteEditor->searchMatchCount() > 0) {
        m_noteEditor->previousSearchMatch();
        updateGlobalSearchStatus();
        return;
    }
    navigateToGlobalSearchHit(prevHitIndex, -1);
}

void MainWindow::handleSearchJumpToMatch(int zeroBasedIndex) {
    if (m_activeSearchQuery.isEmpty() || m_noteEditor == nullptr || zeroBasedIndex < 0) {
        return;
    }

    if (m_activeSearchScope == SearchScope::CurrentNode) {
        if (m_noteEditor->setCurrentSearchMatchIndex(zeroBasedIndex)) {
            updateCurrentNodeSearchStatus(m_noteEditor->searchMatchCount());
        }
        return;
    }

    if (m_globalSearchHits.empty()) {
        return;
    }

    int remaining = zeroBasedIndex;
    for (std::size_t i = 0; i < m_globalSearchHits.size(); ++i) {
        const int hitMatches = std::max(1, m_globalSearchHits[i].matchCount);
        if (remaining < hitMatches) {
            navigateToGlobalSearchHit(static_cast<int>(i), remaining);
            return;
        }
        remaining -= hitMatches;
    }

    const int lastHit = static_cast<int>(m_globalSearchHits.size()) - 1;
    navigateToGlobalSearchHit(lastHit, -1);
}

void MainWindow::handleEditorSearchMatchFocusChanged(int) {
    if (m_activeSearchQuery.isEmpty() || m_noteEditor == nullptr) {
        return;
    }
    if (m_activeSearchScope == SearchScope::CurrentNode) {
        updateCurrentNodeSearchStatus(m_noteEditor->searchMatchCount());
    } else {
        updateGlobalSearchStatus();
    }
}

void MainWindow::handleSearchCleared() {
    m_activeSearchQuery.clear();
    m_activeSearchQuery.squeeze();
    m_globalSearchHits.clear();
    m_globalSearchHits.shrink_to_fit();
    m_currentGlobalHitIndex = -1;
    m_pendingSearchTargetNodeId.reset();
    m_pendingTargetInNodeIndex = 0;

    if (m_noteEditor != nullptr) {
        m_noteEditor->clearSearchHighlights();
        m_noteEditor->setFocus();
    }
}

void MainWindow::handleGlobalSearchResults(const std::vector<SearchHit>& hits) {
    if (m_activeSearchQuery.isEmpty() || m_activeSearchScope != SearchScope::AllNodes) {
        return;
    }

    m_globalSearchHits = hits;
    if (m_globalSearchHits.empty()) {
        m_currentGlobalHitIndex = -1;
        m_pendingSearchTargetNodeId.reset();
        m_pendingTargetInNodeIndex = 0;
        if (m_noteEditor != nullptr) {
            m_noteEditor->clearSearchHighlights();
        }
        if (m_mainToolbar != nullptr) {
            m_mainToolbar->setSearchMatchStatus(-1, 0);
        }
        return;
    }

    int startIndex = 0;
    if (m_sessionController != nullptr && m_sessionController->activeNodeId().has_value()) {
        const NodeId activeId = *m_sessionController->activeNodeId();
        for (std::size_t i = 0; i < m_globalSearchHits.size(); ++i) {
            if (m_globalSearchHits[i].nodeId == activeId) {
                startIndex = static_cast<int>(i);
                break;
            }
        }
    }

    navigateToGlobalSearchHit(startIndex, 0);
}

void MainWindow::navigateToGlobalSearchHit(int hitIndex, int targetInNodeIndex) {
    if (hitIndex < 0 || static_cast<std::size_t>(hitIndex) >= m_globalSearchHits.size()) {
        return;
    }

    m_currentGlobalHitIndex = hitIndex;
    const NodeId targetId = m_globalSearchHits[static_cast<std::size_t>(hitIndex)].nodeId;

    if (m_sessionController != nullptr && m_sessionController->activeNodeId() == targetId) {
        m_pendingSearchTargetNodeId.reset();
        m_pendingTargetInNodeIndex = 0;
        if (m_noteEditor != nullptr) {
            const int matches = m_noteEditor->setSearchQuery(m_activeSearchQuery);
            if (matches > 0) {
                m_globalSearchHits[static_cast<std::size_t>(hitIndex)].matchCount = matches;
                const int resolvedIndex = (targetInNodeIndex < 0)
                                              ? (matches - 1)
                                              : std::clamp(targetInNodeIndex, 0, matches - 1);
                if (resolvedIndex != m_noteEditor->currentSearchMatchIndex()) {
                    m_noteEditor->setCurrentSearchMatchIndex(resolvedIndex);
                }
            }
        }
        updateGlobalSearchStatus();
        return;
    }

    m_pendingSearchTargetNodeId = targetId;
    m_pendingTargetInNodeIndex = targetInNodeIndex;
    updateGlobalSearchStatus();

    if (NodeTreeModel* model = nodeTreeModel(); model != nullptr) {
        const QModelIndex idx = model->indexForNodeId(targetId);
        if (idx.isValid()) {
            if (QTreeView* treeView = sidebarTreeView(); treeView != nullptr) {
                for (QModelIndex ancestor = idx.parent(); ancestor.isValid();
                     ancestor = ancestor.parent()) {
                    treeView->expand(ancestor);
                }
                treeView->setCurrentIndex(idx);
                treeView->scrollTo(idx);
            }
        }
    }

    if (m_sessionController != nullptr && m_sessionController->activeNodeId() != targetId) {
        m_sessionController->selectNode(targetId);
    }
}

void MainWindow::applyActiveSearchToCurrentDocument(NodeId loadedNodeId) {
    if (m_activeSearchQuery.isEmpty() || m_noteEditor == nullptr) {
        return;
    }

    const int bodyMatches = m_noteEditor->setSearchQuery(m_activeSearchQuery);
    if (m_activeSearchScope == SearchScope::CurrentNode) {
        updateCurrentNodeSearchStatus(bodyMatches);
        return;
    }

    if (m_pendingSearchTargetNodeId.has_value() && *m_pendingSearchTargetNodeId == loadedNodeId) {
        if (m_currentGlobalHitIndex >= 0 &&
            static_cast<std::size_t>(m_currentGlobalHitIndex) < m_globalSearchHits.size() &&
            m_globalSearchHits[static_cast<std::size_t>(m_currentGlobalHitIndex)].nodeId ==
                loadedNodeId &&
            bodyMatches > 0) {
            m_globalSearchHits[static_cast<std::size_t>(m_currentGlobalHitIndex)].matchCount =
                bodyMatches;
        }
        if (bodyMatches > 0) {
            const int resolvedIndex =
                (m_pendingTargetInNodeIndex < 0)
                    ? (bodyMatches - 1)
                    : std::clamp(m_pendingTargetInNodeIndex, 0, bodyMatches - 1);
            if (resolvedIndex != m_noteEditor->currentSearchMatchIndex()) {
                m_noteEditor->setCurrentSearchMatchIndex(resolvedIndex);
            }
        }
        m_pendingSearchTargetNodeId.reset();
        m_pendingTargetInNodeIndex = 0;
    }
    updateGlobalSearchStatus();
}

void MainWindow::updateGlobalSearchStatus() {
    if (m_mainToolbar == nullptr) {
        return;
    }
    if (m_globalSearchHits.empty()) {
        m_mainToolbar->setSearchMatchStatus(-1, 0);
        return;
    }

    int totalOccurrences = 0;
    int prefixOccurrences = 0;
    for (std::size_t i = 0; i < m_globalSearchHits.size(); ++i) {
        const int hitMatches = std::max(1, m_globalSearchHits[i].matchCount);
        if (m_currentGlobalHitIndex >= 0 && static_cast<int>(i) < m_currentGlobalHitIndex) {
            prefixOccurrences += hitMatches;
        }
        totalOccurrences += hitMatches;
    }

    int inNodeOffset = 0;
    if (m_currentGlobalHitIndex >= 0 &&
        static_cast<std::size_t>(m_currentGlobalHitIndex) < m_globalSearchHits.size()) {
        const NodeId currentHitNodeId =
            m_globalSearchHits[static_cast<std::size_t>(m_currentGlobalHitIndex)].nodeId;
        const int hitMatches = std::max(
            1, m_globalSearchHits[static_cast<std::size_t>(m_currentGlobalHitIndex)].matchCount);
        if (m_sessionController != nullptr &&
            m_sessionController->activeNodeId() == currentHitNodeId && m_noteEditor != nullptr &&
            m_noteEditor->searchMatchCount() > 0 && m_noteEditor->currentSearchMatchIndex() >= 0) {
            inNodeOffset = m_noteEditor->currentSearchMatchIndex();
        } else if (m_pendingTargetInNodeIndex < 0) {
            inNodeOffset = hitMatches - 1;
        } else {
            inNodeOffset = std::clamp(m_pendingTargetInNodeIndex, 0, hitMatches - 1);
        }
    }

    const int globalIndex =
        (m_currentGlobalHitIndex >= 0) ? (prefixOccurrences + inNodeOffset) : -1;
    m_mainToolbar->setSearchMatchStatus(globalIndex, totalOccurrences);
}

void MainWindow::updateCurrentNodeSearchStatus(int bodyMatchCount) {
    if (m_mainToolbar == nullptr) {
        return;
    }

    if (bodyMatchCount > 0 && m_noteEditor != nullptr) {
        m_mainToolbar->setSearchMatchStatus(m_noteEditor->currentSearchMatchIndex(),
                                            bodyMatchCount);
        return;
    }

    bool titleMatches = false;
    if (!m_activeSearchQuery.isEmpty() && m_sessionController != nullptr &&
        m_sessionController->activeNodeId().has_value()) {
        if (NodeTreeModel* model = nodeTreeModel(); model != nullptr) {
            const QString title = model->titleForNodeId(*m_sessionController->activeNodeId());
            titleMatches =
                !title.isEmpty() && title.contains(m_activeSearchQuery, Qt::CaseInsensitive);
        }
    }

    if (titleMatches) {
        m_mainToolbar->setSearchMatchStatus(0, 1);
    } else {
        m_mainToolbar->setSearchMatchStatus(-1, 0);
    }
}

} // namespace ste
