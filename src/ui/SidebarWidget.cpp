#include "ui/SidebarWidget.h"

#include "models/NodeTreeModel.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPoint>
#include <QShortcut>
#include <QSignalBlocker>
#include <QString>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTextDocument>
#include <QTimer>
#include <QTreeView>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <utility>

namespace ste {

namespace {
constexpr int kMinimumSidebarWidth = 144; // 20% reduction from 180px.
constexpr int kHeadingBaseIndentPx = 8;
constexpr int kHeadingLevelIndentStepPx = 14;
constexpr int kHeadingRightPaddingPx = 8;
constexpr int kHeadingRowVerticalPaddingPx = 6;

// Custom QTreeView that paints crisp white branch guide lines and expand/collapse chevrons
// directly over the pure-black background, independent of desktop icon themes or QSS overrides.
class SidebarTreeView final : public QTreeView {
public:
    using QTreeView::QTreeView;

protected:
    void drawBranches(QPainter* painter, const QRect& rect,
                      const QModelIndex& index) const override {
        if (painter == nullptr || !rect.isValid()) {
            return;
        }

        const int indent = indentation();
        const int midY = rect.center().y();
        const int rightCenterX = rect.right() - (indent / 2);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);

        // White guide lines for nested items and sibling continuation.
        QPen guidePen(QColor(255, 255, 255, 160));
        guidePen.setWidth(1);
        painter->setPen(guidePen);

        const QModelIndex parentIdx = index.parent();
        const bool hasChildren = (model() != nullptr && model()->hasChildren(index));
        const bool isLastChild = (parentIdx.isValid() && model() != nullptr &&
                                  index.row() == model()->rowCount(parentIdx) - 1);

        if (parentIdx.isValid()) {
            if (hasChildren) {
                // Leave a clean gap around the expand/collapse chevron so guide lines never
                // overlap or cross through the chevron glyph.
                constexpr int kChevronClearanceY = 6;
                const int upperEndY = midY - kChevronClearanceY;
                if (upperEndY >= rect.top()) {
                    painter->drawLine(rightCenterX, rect.top(), rightCenterX, upperEndY);
                }
                if (!isLastChild) {
                    const int lowerStartY = midY + kChevronClearanceY;
                    if (lowerStartY <= rect.bottom()) {
                        painter->drawLine(rightCenterX, lowerStartY, rightCenterX, rect.bottom());
                    }
                }
            } else {
                // Vertical stem for this leaf branch slot (full height if more siblings follow).
                painter->drawLine(rightCenterX, rect.top(), rightCenterX,
                                  isLastChild ? midY : rect.bottom());
                // Horizontal tick connecting the vertical stem to this leaf item.
                painter->drawLine(rightCenterX, midY, rect.right() - 2, midY);
            }
        }

        // Draw vertical continuation lines for ancestor levels that still have later siblings.
        QModelIndex ancestor = parentIdx;
        int levelRightX = rightCenterX - indent;
        while (ancestor.isValid() && levelRightX >= rect.left()) {
            const QModelIndex grandParent = ancestor.parent();
            if (grandParent.isValid() && model() != nullptr &&
                ancestor.row() < model()->rowCount(grandParent) - 1) {
                painter->drawLine(levelRightX, rect.top(), levelRightX, rect.bottom());
            }
            ancestor = grandParent;
            levelRightX -= indent;
        }

        // White chevron indicator when the node has children.
        if (hasChildren) {
            painter->setRenderHint(QPainter::Antialiasing, true);
            QPen chevronPen(QColor(Qt::white));
            chevronPen.setWidthF(1.6);
            chevronPen.setCapStyle(Qt::RoundCap);
            chevronPen.setJoinStyle(Qt::RoundJoin);
            painter->setPen(chevronPen);

            const qreal cx = static_cast<qreal>(rightCenterX);
            const qreal cy = static_cast<qreal>(midY);
            if (isExpanded(index)) {
                painter->drawLine(QPointF(cx - 3.5, cy - 1.5), QPointF(cx, cy + 2.5));
                painter->drawLine(QPointF(cx, cy + 2.5), QPointF(cx + 3.5, cy - 1.5));
            } else {
                painter->drawLine(QPointF(cx - 1.5, cy - 3.5), QPointF(cx + 2.5, cy));
                painter->drawLine(QPointF(cx + 2.5, cy), QPointF(cx - 1.5, cy + 3.5));
            }
        }

        painter->restore();
    }
};

class HeadingItemDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);

        const QWidget* widget = opt.widget;
        QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
        style->drawPrimitive(QStyle::PE_PanelItemViewItem, &opt, painter, widget);

        const int level = std::clamp(index.data(SidebarWidget::kHeadingLevelRole).toInt(), 1, 3);
        const int leftIndent = kHeadingBaseIndentPx + (level - 1) * kHeadingLevelIndentStepPx;

        QFont font = opt.font;
        QColor textColor(Qt::white);
        if (level == 1) {
            font.setBold(true);
            textColor = QColor(Qt::white);
        } else if (level == 2) {
            textColor = QColor(0xDD, 0xDD, 0xDD);
        } else {
            textColor = QColor(0xB0, 0xB0, 0xB0);
        }

        if (opt.state.testFlag(QStyle::State_Selected) ||
            opt.state.testFlag(QStyle::State_MouseOver)) {
            textColor = opt.palette.color(QPalette::HighlightedText);
        }

        const QRect textRect = opt.rect.adjusted(leftIndent, 0, -kHeadingRightPaddingPx, 0);
        const QFontMetrics metrics(font);
        const QString elided = metrics.elidedText(opt.text, Qt::ElideRight, textRect.width());

        painter->save();
        painter->setFont(font);
        painter->setPen(textColor);
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, elided);
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QFontMetrics metrics(opt.font);
        return QSize(opt.rect.width(), metrics.height() + kHeadingRowVerticalPaddingPx);
    }
};

// Keeps cut tree nodes dimmed even while selected or hovered (QSS :selected/:hover
// otherwise overrides Qt::ForegroundRole with pure white).
class SidebarTreeItemDelegate final : public QStyledItemDelegate {
public:
    explicit SidebarTreeItemDelegate(const NodeTreeModel* model, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), m_model(model) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        if (m_model == nullptr || m_model->cutNodeId() == 0 ||
            m_model->nodeIdForIndex(index) != m_model->cutNodeId()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }

        QStyleOptionViewItem opt{option};
        initStyleOption(&opt, index);

        const QWidget* widget = opt.widget;
        QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
        const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, widget);
        const QString text = opt.text;
        opt.text.clear();

        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

        const QFontMetrics metrics{opt.font};
        const QString elided = metrics.elidedText(text, opt.textElideMode, textRect.width());

        painter->save();
        painter->setFont(opt.font);
        painter->setPen(QColor{0x88, 0x88, 0x88});
        painter->drawText(textRect, static_cast<int>(opt.displayAlignment), elided);
        painter->restore();
    }

private:
    const NodeTreeModel* m_model = nullptr;
};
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
    darkPalette.setColor(QPalette::Highlight, QColor(0x48, 0x48, 0x48));
    darkPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    setPalette(darkPalette);
    setAutoFillBackground(true);

    m_nodeTreeModel = new NodeTreeModel(this);

    m_treeView = new SidebarTreeView(this);
    m_treeView->setObjectName(QStringLiteral("sidebarTreeView"));
    m_treeView->setModel(m_nodeTreeModel);
    m_treeView->setItemDelegate(new SidebarTreeItemDelegate(m_nodeTreeModel, m_treeView));
    m_treeView->setHeaderHidden(true);
    m_treeView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_treeView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_treeView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_treeView->setExpandsOnDoubleClick(false);
    m_treeView->setUniformRowHeights(true);
    m_treeView->setAnimated(false);
    m_treeView->setMouseTracking(true);
    if (m_treeView->viewport() != nullptr) {
        m_treeView->viewport()->setAttribute(Qt::WA_Hover, true);
    }
    m_treeView->setPalette(darkPalette);
    m_treeView->setDragEnabled(true);
    m_treeView->setAcceptDrops(true);
    m_treeView->setDropIndicatorShown(true);
    m_treeView->setDragDropMode(QAbstractItemView::InternalMove);
    m_treeView->setDefaultDropAction(Qt::MoveAction);
    m_treeView->setContextMenuPolicy(Qt::CustomContextMenu);

    // Hidden-by-default lower heading index container (FR-08, FR-17).
    m_headingIndexContainer = new QWidget(this);
    m_headingIndexContainer->setObjectName(QStringLiteral("headingIndexContainer"));
    m_headingIndexContainer->setPalette(darkPalette);
    m_headingIndexContainer->setAutoFillBackground(true);
    m_headingIndexContainer->setVisible(false);

    auto* headingLayout = new QVBoxLayout(m_headingIndexContainer);
    headingLayout->setContentsMargins(0, 0, 0, 0);
    headingLayout->setSpacing(0);

    m_headingHeaderLabel = new QLabel(QStringLiteral("Node Headings"), m_headingIndexContainer);
    m_headingHeaderLabel->setObjectName(QStringLiteral("headingIndexHeader"));
    m_headingHeaderLabel->setPalette(darkPalette);
    headingLayout->addWidget(m_headingHeaderLabel);

    m_headingEmptyLabel = new QLabel(QStringLiteral("No headings"), m_headingIndexContainer);
    m_headingEmptyLabel->setObjectName(QStringLiteral("headingIndexEmptyLabel"));
    m_headingEmptyLabel->setPalette(darkPalette);
    headingLayout->addWidget(m_headingEmptyLabel);

    m_headingListWidget = new QListWidget(m_headingIndexContainer);
    m_headingListWidget->setObjectName(QStringLiteral("headingIndexList"));
    m_headingListWidget->setFrameShape(QFrame::NoFrame);
    m_headingListWidget->setUniformItemSizes(true);
    m_headingListWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_headingListWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_headingListWidget->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_headingListWidget->setTextElideMode(Qt::ElideRight);
    m_headingListWidget->setMouseTracking(true);
    if (m_headingListWidget->viewport() != nullptr) {
        m_headingListWidget->viewport()->setAttribute(Qt::WA_Hover, true);
    }
    m_headingListWidget->setPalette(darkPalette);
    m_headingListWidget->setAutoFillBackground(true);
    m_headingListWidget->setItemDelegate(new HeadingItemDelegate(m_headingListWidget));
    headingLayout->addWidget(m_headingListWidget, 1);

    m_headingDebounceTimer = new QTimer(this);
    m_headingDebounceTimer->setSingleShot(true);
    m_headingDebounceTimer->setInterval(kHeadingRebuildDebounceMs);

    addWidget(m_treeView);
    addWidget(m_headingIndexContainer);
    setStretchFactor(0, 1);
    setStretchFactor(1, 0);

    m_renameShortcut =
        new QShortcut(QKeySequence(Qt::Key_F2), m_treeView, nullptr, nullptr, Qt::WidgetShortcut);
    m_copyNodeShortcut =
        new QShortcut(QKeySequence::Copy, m_treeView, nullptr, nullptr, Qt::WidgetShortcut);
    m_cutNodeShortcut =
        new QShortcut(QKeySequence::Cut, m_treeView, nullptr, nullptr, Qt::WidgetShortcut);
    m_pasteNodeShortcut =
        new QShortcut(QKeySequence::Paste, m_treeView, nullptr, nullptr, Qt::WidgetShortcut);

    connect(m_treeView, &QWidget::customContextMenuRequested, this,
            &SidebarWidget::showContextMenu);
    connect(m_treeView, &QTreeView::doubleClicked, this, &SidebarWidget::onTreeNodeDoubleClicked);
    connect(m_renameShortcut, &QShortcut::activated, this,
            &SidebarWidget::triggerRenameCurrentNode);
    connect(m_copyNodeShortcut, &QShortcut::activated, this, [this]() {
        const NodeId id = m_nodeTreeModel->nodeIdForIndex(m_treeView->currentIndex());
        if (id != 0) {
            copyNodeToClipboard(id);
        }
    });
    connect(m_cutNodeShortcut, &QShortcut::activated, this, [this]() {
        const NodeId id = m_nodeTreeModel->nodeIdForIndex(m_treeView->currentIndex());
        if (id != 0) {
            cutNodeToClipboard(id);
        }
    });
    connect(m_pasteNodeShortcut, &QShortcut::activated, this, [this]() {
        const QModelIndex current = m_treeView->currentIndex();
        const std::optional<NodeId> targetParent =
            current.isValid() ? std::optional<NodeId>{m_nodeTreeModel->nodeIdForIndex(current)}
                              : std::nullopt;
        pasteNodeInto(targetParent);
    });
    connect(m_nodeTreeModel, &NodeTreeModel::nodeMoveRequested, this,
            &SidebarWidget::moveNodeRequested);
    connect(m_nodeTreeModel, &NodeTreeModel::nodeRenameRequested, this,
            &SidebarWidget::renameNodeRequested);
    connect(m_headingDebounceTimer, &QTimer::timeout, this,
            &SidebarWidget::onHeadingDebounceTimeout);
    connect(m_headingListWidget, &QListWidget::itemClicked, this,
            &SidebarWidget::onHeadingItemClicked);
    connect(m_headingListWidget, &QListWidget::itemActivated, this,
            &SidebarWidget::onHeadingItemActivated);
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

QListWidget* SidebarWidget::headingListWidget() const noexcept {
    return m_headingListWidget;
}

const HeadingIndex& SidebarWidget::headingIndex() const noexcept {
    return m_headingIndex;
}

void SidebarWidget::setConfirmationCallback(ConfirmationCallback callback) {
    m_confirmationCallback = std::move(callback);
}

void SidebarWidget::copyNodeToClipboard(NodeId id) {
    if (id == 0 || !m_nodeTreeModel->indexForNodeId(id).isValid()) {
        return;
    }
    m_clipboardMode = NodeClipboardMode::Copy;
    m_clipboardNodeId = id;
    m_nodeTreeModel->setCutNodeId(0);
}

void SidebarWidget::cutNodeToClipboard(NodeId id) {
    if (id == 0 || !m_nodeTreeModel->indexForNodeId(id).isValid()) {
        return;
    }
    m_clipboardMode = NodeClipboardMode::Cut;
    m_clipboardNodeId = id;
    m_nodeTreeModel->setCutNodeId(id);
}

bool SidebarWidget::canPasteNodeInto(std::optional<NodeId> targetParentId) const {
    if (m_clipboardMode == NodeClipboardMode::None || m_clipboardNodeId == 0) {
        return false;
    }
    if (!m_nodeTreeModel->indexForNodeId(m_clipboardNodeId).isValid()) {
        return false;
    }
    if (targetParentId.has_value() && !m_nodeTreeModel->indexForNodeId(*targetParentId).isValid()) {
        return false;
    }
    if (m_clipboardMode == NodeClipboardMode::Cut &&
        m_nodeTreeModel->wouldCreateCycle(m_clipboardNodeId, targetParentId)) {
        return false;
    }
    return true;
}

void SidebarWidget::pasteNodeInto(std::optional<NodeId> targetParentId) {
    if (!canPasteNodeInto(targetParentId)) {
        return;
    }
    const NodeId sourceId = m_clipboardNodeId;
    const NodeClipboardMode mode = m_clipboardMode;
    const QModelIndex parentIdx = targetParentId.has_value()
                                      ? m_nodeTreeModel->indexForNodeId(*targetParentId)
                                      : QModelIndex{};
    const int targetRow = m_nodeTreeModel->rowCount(parentIdx);

    if (mode == NodeClipboardMode::Cut) {
        clearNodeClipboard();
        emit moveNodeRequested(sourceId, targetParentId, targetRow);
    } else if (mode == NodeClipboardMode::Copy) {
        emit copyNodeToParentRequested(sourceId, targetParentId, targetRow);
    }
}

void SidebarWidget::clearNodeClipboard() {
    m_clipboardMode = NodeClipboardMode::None;
    m_clipboardNodeId = 0;
    if (m_nodeTreeModel != nullptr) {
        m_nodeTreeModel->setCutNodeId(0);
    }
}

std::unique_ptr<QMenu> SidebarWidget::createContextMenu(const QModelIndex& index) {
    if (!index.isValid()) {
        auto menu = std::make_unique<QMenu>(this);
        menu->setObjectName(QStringLiteral("sidebarContextMenu"));

        QAction* addNodeAction = menu->addAction(QStringLiteral("Add node"));
        addNodeAction->setObjectName(QStringLiteral("addRootNodeAction"));
        connect(addNodeAction, &QAction::triggered, this,
                [this]() { emit addSiblingRequested(0); });

        menu->addSeparator();
        QAction* pasteRootAction = menu->addAction(QStringLiteral("Paste node"));
        pasteRootAction->setObjectName(QStringLiteral("pasteNodeAction"));
        pasteRootAction->setShortcut(QKeySequence::Paste);
        pasteRootAction->setEnabled(canPasteNodeInto(std::nullopt));
        connect(pasteRootAction, &QAction::triggered, this,
                [this]() { pasteNodeInto(std::nullopt); });
        return menu;
    }

    if (index.model() != m_nodeTreeModel) {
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

    QAction* copyAction = menu->addAction(QStringLiteral("Copy node"));
    copyAction->setObjectName(QStringLiteral("copyNodeAction"));
    copyAction->setShortcut(QKeySequence::Copy);
    connect(copyAction, &QAction::triggered, this,
            [this, nodeId]() { copyNodeToClipboard(nodeId); });

    QAction* cutAction = menu->addAction(QStringLiteral("Cut node"));
    cutAction->setObjectName(QStringLiteral("cutNodeAction"));
    cutAction->setShortcut(QKeySequence::Cut);
    connect(cutAction, &QAction::triggered, this, [this, nodeId]() { cutNodeToClipboard(nodeId); });

    QAction* pasteAction = menu->addAction(QStringLiteral("Paste node (as child)"));
    pasteAction->setObjectName(QStringLiteral("pasteNodeAction"));
    pasteAction->setShortcut(QKeySequence::Paste);
    pasteAction->setEnabled(canPasteNodeInto(nodeId));
    connect(pasteAction, &QAction::triggered, this, [this, nodeId]() { pasteNodeInto(nodeId); });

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

    if (m_clipboardNodeId != 0 && !m_nodeTreeModel->indexForNodeId(m_clipboardNodeId).isValid()) {
        clearNodeClipboard();
    } else if (m_clipboardMode == NodeClipboardMode::Cut && m_clipboardNodeId != 0) {
        m_nodeTreeModel->setCutNodeId(m_clipboardNodeId);
    }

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

void SidebarWidget::scheduleHeadingIndexRebuild(const QTextDocument* doc) {
    if (doc == nullptr) {
        clearHeadingIndex();
        return;
    }

    m_pendingHeadingDocument = doc;
    m_headingDebounceTimer->start(kHeadingRebuildDebounceMs);
}

void SidebarWidget::rebuildHeadingIndexNow(const QTextDocument* doc) {
    m_headingDebounceTimer->stop();
    m_pendingHeadingDocument = doc;

    if (doc == nullptr) {
        m_headingIndex.clear();
        syncHeadingListWidget();
        return;
    }

    m_headingIndex.rebuildFromDocument(*doc);
    syncHeadingListWidget();
}

void SidebarWidget::clearHeadingIndex() {
    m_headingDebounceTimer->stop();
    m_pendingHeadingDocument.clear();
    m_headingIndex.clear();
    syncHeadingListWidget();
}

void SidebarWidget::onHeadingDebounceTimeout() {
    if (m_pendingHeadingDocument.isNull()) {
        clearHeadingIndex();
        return;
    }

    rebuildHeadingIndexNow(m_pendingHeadingDocument.data());
}

void SidebarWidget::onHeadingItemClicked(QListWidgetItem* item) {
    if (item == nullptr) {
        return;
    }

    const int blockNumber = item->data(kHeadingBlockNumberRole).toInt();
    emit headingActivated(blockNumber);

    if (m_headingListWidget->style()->styleHint(QStyle::SH_ItemView_ActivateItemOnSingleClick,
                                                nullptr, m_headingListWidget) != 0) {
        m_suppressNextHeadingActivate = true;
        QMetaObject::invokeMethod(
            this, [this]() { m_suppressNextHeadingActivate = false; }, Qt::QueuedConnection);
    }
}

void SidebarWidget::onHeadingItemActivated(QListWidgetItem* item) {
    if (item == nullptr) {
        return;
    }

    if (m_suppressNextHeadingActivate) {
        m_suppressNextHeadingActivate = false;
        return;
    }

    emit headingActivated(item->data(kHeadingBlockNumberRole).toInt());
}

void SidebarWidget::syncHeadingListWidget() {
    if (m_headingListWidget == nullptr) {
        return;
    }

    std::optional<int> selectedBlockNumber;
    if (const QListWidgetItem* current = m_headingListWidget->currentItem(); current != nullptr) {
        selectedBlockNumber = current->data(kHeadingBlockNumberRole).toInt();
    }

    const QSignalBlocker blocker(m_headingListWidget);
    m_headingListWidget->clear();

    const auto& entries = m_headingIndex.entries();
    int restoreRow = -1;
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        const HeadingEntry& entry = entries[static_cast<std::size_t>(i)];
        auto* item = new QListWidgetItem(entry.text, m_headingListWidget);
        item->setData(kHeadingBlockNumberRole, entry.blockNumber);
        item->setData(kHeadingLevelRole, entry.level);
        item->setToolTip(entry.text);
        if (selectedBlockNumber.has_value() && *selectedBlockNumber == entry.blockNumber) {
            restoreRow = i;
        }
    }

    if (restoreRow >= 0) {
        m_headingListWidget->setCurrentRow(restoreRow);
    }

    const bool hasHeadings = !entries.empty();
    if (m_headingEmptyLabel != nullptr) {
        m_headingEmptyLabel->setVisible(!hasHeadings);
    }
    if (m_headingIndexContainer != nullptr) {
        const bool wasVisible = m_headingIndexContainer->isVisible();
        m_headingIndexContainer->setVisible(hasHeadings);
        if (hasHeadings && !wasVisible) {
            const int totalHeight = height() > 0 ? height() : 400;
            const int half = totalHeight / 2;
            setSizes({half, totalHeight - half});
        }
    }
}

void SidebarWidget::showContextMenu(const QPoint& pos) {
    const QModelIndex index = m_treeView->indexAt(pos);
    if (index.isValid()) {
        m_treeView->setCurrentIndex(index);
    }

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

void SidebarWidget::onTreeNodeDoubleClicked(const QModelIndex& index) {
    if (!index.isValid()) {
        return;
    }

    const bool hasChildren = m_nodeTreeModel->rowCount(index) > 0;
    if (hasChildren && !m_treeView->isExpanded(index)) {
        m_treeView->expand(index);
        return;
    }

    m_treeView->setCurrentIndex(index);
    m_treeView->edit(index);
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
