#include "app/SessionController.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseWorker.h"
#include "ui/MainWindow.h"
#include "ui/SidebarWidget.h"
#include "ui/TrashDialog.h"

#include <QMenu>
#include <QMetaObject>
#include <QModelIndex>
#include <QObject>
#include <QString>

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

    if (m_sessionController != nullptr) {
        m_sessionController->clearSession();
    }
    clearCachedDocuments();
    if (hadWorker) {
        clearEditorContent();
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
    m_workerConnections.push_back(connect(this, &MainWindow::moveNodeRequested, worker,
                                          &DatabaseWorker::moveNode, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::moveToTrashRequested, worker,
                                          &DatabaseWorker::moveToTrash, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::deletePermanentlyRequested, worker,
                                          &DatabaseWorker::deletePermanently,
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

} // namespace ste
