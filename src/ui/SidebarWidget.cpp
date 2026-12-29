#include "ui/SidebarWidget.h"

#include "models/NodeTreeModel.h"

#include <QAbstractItemView>
#include <QAction>
#include <QColor>
#include <QKeySequence>
#include <QMenu>
#include <QMessageBox>
#include <QPalette>
#include <QPoint>
#include <QShortcut>
#include <QString>
#include <QTreeView>
#include <QWidget>

#include <utility>

namespace ste {

namespace {
constexpr int kMinimumSidebarWidth = 180;
} // namespace

SidebarWidget::SidebarWidget(QWidget* parent) : QSplitter(Qt::Vertical, parent) {
    setObjectName(QStringLiteral("sidebarSplitter"));
    setChildrenCollapsible(false);
    setMinimumWidth(kMinimumSidebarWidth);

    // Fixed pure-black theme (#000000) with high-contrast foreground text (FR-04).
    QPalette darkPalette = palette();
    darkPalette.setColor(QPalette::Window, QColor(Qt::black));
    darkPalette.setColor(QPalette::Base, QColor(Qt::black));
    darkPalette.setColor(QPalette::AlternateBase, QColor(0x0D, 0x0D, 0x0D));
    darkPalette.setColor(QPalette::WindowText, QColor(Qt::white));
    darkPalette.setColor(QPalette::Text, QColor(Qt::white));
    darkPalette.setColor(QPalette::Highlight, QColor(0x22, 0x22, 0x22));
    darkPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    setPalette(darkPalette);
    setAutoFillBackground(true);

    m_nodeTreeModel = new NodeTreeModel(this);

    m_treeView = new QTreeView(this);
    m_treeView->setObjectName(QStringLiteral("sidebarTreeView"));
    m_treeView->setModel(m_nodeTreeModel);
    m_treeView->setHeaderHidden(true);
    m_treeView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_treeView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_treeView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_treeView->setUniformRowHeights(true);
    m_treeView->setAnimated(false);
    m_treeView->setPalette(darkPalette);
    m_treeView->setDragEnabled(true);
    m_treeView->setAcceptDrops(true);
    m_treeView->setDropIndicatorShown(true);
    m_treeView->setDragDropMode(QAbstractItemView::InternalMove);
    m_treeView->setDefaultDropAction(Qt::MoveAction);
    m_treeView->setContextMenuPolicy(Qt::CustomContextMenu);

    // Hidden-by-default lower heading index container (FR-08).
    m_headingIndexContainer = new QWidget(this);
    m_headingIndexContainer->setObjectName(QStringLiteral("headingIndexContainer"));
    m_headingIndexContainer->setPalette(darkPalette);
    m_headingIndexContainer->setAutoFillBackground(true);
    m_headingIndexContainer->setVisible(false);

    addWidget(m_treeView);
    addWidget(m_headingIndexContainer);
    setStretchFactor(0, 1);
    setStretchFactor(1, 0);

    m_renameShortcut =
        new QShortcut(QKeySequence(Qt::Key_F2), m_treeView, nullptr, nullptr, Qt::WidgetShortcut);

    connect(m_treeView, &QWidget::customContextMenuRequested, this,
            &SidebarWidget::showContextMenu);
    connect(m_renameShortcut, &QShortcut::activated, this,
            &SidebarWidget::triggerRenameCurrentNode);
    connect(m_nodeTreeModel, &NodeTreeModel::nodeMoveRequested, this,
            &SidebarWidget::moveNodeRequested);
    connect(m_nodeTreeModel, &NodeTreeModel::nodeRenameRequested, this,
            &SidebarWidget::renameNodeRequested);
}

NodeTreeModel* SidebarWidget::nodeTreeModel() const noexcept {
    return m_nodeTreeModel;
}

QTreeView* SidebarWidget::treeView() const noexcept {
    return m_treeView;
}

QWidget* SidebarWidget::headingIndexContainer() const noexcept {
    return m_headingIndexContainer;
}

void SidebarWidget::setConfirmationCallback(ConfirmationCallback callback) {
    m_confirmationCallback = std::move(callback);
}

std::unique_ptr<QMenu> SidebarWidget::createContextMenu(const QModelIndex& index) {
    if (!index.isValid() || index.model() != m_nodeTreeModel) {
        return nullptr;
    }

    const NodeId nodeId = m_nodeTreeModel->nodeIdForIndex(index);
    if (nodeId == 0) {
        return nullptr;
    }

    const QString nodeTitle = m_nodeTreeModel->titleForNodeId(nodeId);
    auto menu = std::make_unique<QMenu>(this);
    menu->setObjectName(QStringLiteral("sidebarContextMenu"));

    QAction* addSiblingAction = menu->addAction(QStringLiteral("Add node (sibling)"));
    addSiblingAction->setObjectName(QStringLiteral("addSiblingAction"));
    connect(addSiblingAction, &QAction::triggered, this,
            [this, nodeId]() { emit addSiblingRequested(nodeId); });

    QAction* addChildAction = menu->addAction(QStringLiteral("Add child (subnode)"));
    addChildAction->setObjectName(QStringLiteral("addChildAction"));
    connect(addChildAction, &QAction::triggered, this,
            [this, nodeId]() { emit addChildRequested(nodeId); });

    QAction* renameAction = menu->addAction(QStringLiteral("Rename node"));
    renameAction->setObjectName(QStringLiteral("renameNodeAction"));
    renameAction->setShortcut(QKeySequence(Qt::Key_F2));
    connect(renameAction, &QAction::triggered, this, [this, nodeId]() {
        const QModelIndex currentIdx = m_nodeTreeModel->indexForNodeId(nodeId);
        if (currentIdx.isValid()) {
            m_treeView->setCurrentIndex(currentIdx);
            m_treeView->edit(currentIdx);
        }
    });

    QAction* duplicateAction = menu->addAction(QStringLiteral("Duplicate node and subtrees"));
    duplicateAction->setObjectName(QStringLiteral("duplicateNodeAction"));
    connect(duplicateAction, &QAction::triggered, this,
            [this, nodeId]() { emit duplicateNodeRequested(nodeId); });

    menu->addSeparator();

    QAction* moveUpAction = menu->addAction(QStringLiteral("Move 1 level up"));
    moveUpAction->setObjectName(QStringLiteral("moveLevelUpAction"));
    moveUpAction->setEnabled(m_nodeTreeModel->canMoveLevelUp(nodeId));
    connect(moveUpAction, &QAction::triggered, this, [this, nodeId]() {
        const auto target = m_nodeTreeModel->moveLevelUpTarget(nodeId);
        if (target.has_value()) {
            emit moveNodeRequested(nodeId, target->parentId, target->row);
        }
    });

    QAction* moveDownAction = menu->addAction(QStringLiteral("Move 1 level down"));
    moveDownAction->setObjectName(QStringLiteral("moveLevelDownAction"));
    moveDownAction->setEnabled(m_nodeTreeModel->canMoveLevelDown(nodeId));
    connect(moveDownAction, &QAction::triggered, this, [this, nodeId]() {
        const auto target = m_nodeTreeModel->moveLevelDownTarget(nodeId);
        if (target.has_value()) {
            emit moveNodeRequested(nodeId, target->parentId, target->row);
        }
    });

    menu->addSeparator();

    QAction* trashAction = menu->addAction(QStringLiteral("Delete (move to trash)"));
    trashAction->setObjectName(QStringLiteral("moveToTrashAction"));
    connect(trashAction, &QAction::triggered, this, [this, nodeId, nodeTitle]() {
        const bool confirmed =
            confirmAction(QStringLiteral("Move to Trash"),
                          QStringLiteral("Move \"%1\" to the trash?").arg(nodeTitle), false);
        if (confirmed) {
            emit moveToTrashRequested(nodeId);
        }
    });

    QAction* permanentDeleteAction = menu->addAction(QStringLiteral("Delete permanently"));
    permanentDeleteAction->setObjectName(QStringLiteral("deletePermanentlyAction"));
    connect(permanentDeleteAction, &QAction::triggered, this, [this, nodeId, nodeTitle]() {
        const bool firstConfirmed = confirmAction(
            QStringLiteral("Delete Permanently"),
            QStringLiteral("Permanently delete \"%1\" and all its subnodes?").arg(nodeTitle), true);
        if (!firstConfirmed) {
            return;
        }
        const bool secondConfirmed =
            confirmAction(QStringLiteral("Confirm Permanent Deletion"),
                          QStringLiteral("This action is irreversible. Permanently delete \"%1\"?")
                              .arg(nodeTitle),
                          true);
        if (secondConfirmed) {
            emit deletePermanentlyRequested(nodeId);
        }
    });

    return menu;
}

void SidebarWidget::expandAllNodes() {
    m_treeView->expandAll();
}

void SidebarWidget::collapseAllNodes() {
    m_treeView->collapseAll();
}

void SidebarWidget::applyTreeNodesUpdate(std::vector<NodeMeta> activeNodes,
                                         std::optional<NodeId> focusNodeId) {
    const std::vector<NodeId> expandedNodeIds = collectExpandedNodeIds();

    m_nodeTreeModel->resetFromMetadata(std::move(activeNodes));

    for (const NodeId id : expandedNodeIds) {
        const QModelIndex idx = m_nodeTreeModel->indexForNodeId(id);
        if (idx.isValid()) {
            m_treeView->expand(idx);
        }
    }

    if (!focusNodeId.has_value()) {
        return;
    }

    const QModelIndex targetIdx = m_nodeTreeModel->indexForNodeId(*focusNodeId);
    if (!targetIdx.isValid()) {
        return;
    }

    QModelIndex ancestor = m_nodeTreeModel->parent(targetIdx);
    while (ancestor.isValid()) {
        m_treeView->expand(ancestor);
        ancestor = m_nodeTreeModel->parent(ancestor);
    }

    m_treeView->setCurrentIndex(targetIdx);
    m_treeView->scrollTo(targetIdx);
}

void SidebarWidget::showContextMenu(const QPoint& pos) {
    const QModelIndex index = m_treeView->indexAt(pos);
    if (!index.isValid()) {
        return;
    }

    m_treeView->setCurrentIndex(index);
    auto menu = createContextMenu(index);
    if (menu) {
        menu->exec(m_treeView->viewport()->mapToGlobal(pos));
    }
}

void SidebarWidget::triggerRenameCurrentNode() {
    const QModelIndex current = m_treeView->currentIndex();
    if (current.isValid()) {
        m_treeView->edit(current);
    }
}

bool SidebarWidget::confirmAction(const QString& title, const QString& message,
                                  bool isDestructive) {
    if (m_confirmationCallback) {
        return m_confirmationCallback(title, message, isDestructive);
    }

    const QMessageBox::StandardButton choice =
        isDestructive ? QMessageBox::warning(this, title, message,
                                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                      : QMessageBox::question(this, title, message,
                                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    return choice == QMessageBox::Yes;
}

std::vector<NodeId> SidebarWidget::collectExpandedNodeIds() const {
    std::vector<NodeId> expanded;
    std::vector<QModelIndex> stack;
    stack.emplace_back();

    while (!stack.empty()) {
        const QModelIndex parentIdx = stack.back();
        stack.pop_back();
        const int rows = m_nodeTreeModel->rowCount(parentIdx);
        for (int row = 0; row < rows; ++row) {
            const QModelIndex childIdx = m_nodeTreeModel->index(row, 0, parentIdx);
            if (!childIdx.isValid()) {
                continue;
            }
            if (m_treeView->isExpanded(childIdx)) {
                const NodeId id = m_nodeTreeModel->nodeIdForIndex(childIdx);
                if (id != 0) {
                    expanded.push_back(id);
                }
            }
            if (m_nodeTreeModel->rowCount(childIdx) > 0) {
                stack.push_back(childIdx);
            }
        }
    }

    return expanded;
}

} // namespace ste
