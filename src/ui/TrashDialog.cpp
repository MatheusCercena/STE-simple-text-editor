#include "ui/TrashDialog.h"

#include <QAbstractItemView>
#include <QColor>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <utility>

namespace ste {

namespace {
constexpr int kDefaultDialogWidth = 560;
constexpr int kDefaultDialogHeight = 380;
constexpr int kColumnTitle = 0;
constexpr int kColumnDeletedAt = 1;

QString formatDeletedTimestamp(std::int64_t timestampUtc) {
    if (timestampUtc <= 0) {
        return QStringLiteral("—");
    }
    return QDateTime::fromSecsSinceEpoch(timestampUtc).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}
} // namespace

TrashDialog::TrashDialog(QWidget* parent) : QDialog(parent) {
    setObjectName(QStringLiteral("trashDialog"));
    setWindowTitle(QStringLiteral("Trash"));
    setModal(true);
    resize(kDefaultDialogWidth, kDefaultDialogHeight);

    QPalette darkPalette = palette();
    darkPalette.setColor(QPalette::Window, QColor(Qt::black));
    darkPalette.setColor(QPalette::Base, QColor(Qt::black));
    darkPalette.setColor(QPalette::AlternateBase, QColor(0x0D, 0x0D, 0x0D));
    darkPalette.setColor(QPalette::WindowText, QColor(Qt::white));
    darkPalette.setColor(QPalette::Text, QColor(Qt::white));
    darkPalette.setColor(QPalette::Button, QColor(0x14, 0x14, 0x14));
    darkPalette.setColor(QPalette::ButtonText, QColor(Qt::white));
    darkPalette.setColor(QPalette::Highlight, QColor(0x22, 0x22, 0x22));
    darkPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    setPalette(darkPalette);
    setAutoFillBackground(true);

    setStyleSheet(
        QStringLiteral("QDialog#trashDialog { background-color: #000000; color: #FFFFFF; }"
                       "QLabel { color: #FFFFFF; }"
                       "QLabel#trashStatusLabel { color: #B0B0B0; }"
                       "QLabel#trashErrorLabel { color: #FF6B6B; }"
                       "QTreeWidget#trashListWidget {"
                       "  background-color: #000000;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid #2A2A2A;"
                       "  outline: 0;"
                       "}"
                       "QTreeWidget#trashListWidget::item { padding: 4px 6px; }"
                       "QTreeWidget#trashListWidget::item:selected {"
                       "  background-color: #222222;"
                       "  color: #FFFFFF;"
                       "}"
                       "QTreeWidget#trashListWidget::item:hover { background-color: #141414; }"
                       "QHeaderView::section {"
                       "  background-color: #0D0D0D;"
                       "  color: #CCCCCC;"
                       "  border: none;"
                       "  border-bottom: 1px solid #2A2A2A;"
                       "  padding: 4px 6px;"
                       "}"
                       "QPushButton {"
                       "  background-color: #141414;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid #2A2A2A;"
                       "  padding: 5px 12px;"
                       "}"
                       "QPushButton:hover { background-color: #222222; }"
                       "QPushButton:disabled { color: #666666; border-color: #1A1A1A; }"));

    auto* rootLayout = new QVBoxLayout(this);

    m_statusLabel = new QLabel(QStringLiteral("Trash is empty."), this);
    m_statusLabel->setObjectName(QStringLiteral("trashStatusLabel"));
    rootLayout->addWidget(m_statusLabel);

    m_errorLabel = new QLabel(this);
    m_errorLabel->setObjectName(QStringLiteral("trashErrorLabel"));
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setVisible(false);
    rootLayout->addWidget(m_errorLabel);

    m_treeWidget = new QTreeWidget(this);
    m_treeWidget->setObjectName(QStringLiteral("trashListWidget"));
    m_treeWidget->setColumnCount(2);
    m_treeWidget->setHeaderLabels({QStringLiteral("Title"), QStringLiteral("Deleted")});
    m_treeWidget->setRootIsDecorated(false);
    m_treeWidget->setUniformRowHeights(true);
    m_treeWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_treeWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_treeWidget->setAllColumnsShowFocus(true);
    m_treeWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_treeWidget->header()->setSectionResizeMode(kColumnTitle, QHeaderView::Stretch);
    m_treeWidget->header()->setSectionResizeMode(kColumnDeletedAt, QHeaderView::ResizeToContents);
    rootLayout->addWidget(m_treeWidget, 1);

    auto* buttonLayout = new QHBoxLayout();

    m_restoreButton = new QPushButton(QStringLiteral("Restore"), this);
    m_restoreButton->setObjectName(QStringLiteral("restoreButton"));
    buttonLayout->addWidget(m_restoreButton);

    m_deletePermanentlyButton = new QPushButton(QStringLiteral("Delete Permanently"), this);
    m_deletePermanentlyButton->setObjectName(QStringLiteral("deletePermanentlyButton"));
    buttonLayout->addWidget(m_deletePermanentlyButton);

    m_emptyTrashButton = new QPushButton(QStringLiteral("Empty Trash"), this);
    m_emptyTrashButton->setObjectName(QStringLiteral("emptyTrashButton"));
    buttonLayout->addWidget(m_emptyTrashButton);

    buttonLayout->addStretch(1);

    m_closeButton = new QPushButton(QStringLiteral("Close"), this);
    m_closeButton->setObjectName(QStringLiteral("closeButton"));
    buttonLayout->addWidget(m_closeButton);

    rootLayout->addLayout(buttonLayout);

    connect(m_treeWidget, &QTreeWidget::itemSelectionChanged, this,
            &TrashDialog::updateButtonStates);
    connect(m_restoreButton, &QPushButton::clicked, this, &TrashDialog::onRestoreClicked);
    connect(m_deletePermanentlyButton, &QPushButton::clicked, this,
            &TrashDialog::onDeletePermanentlyClicked);
    connect(m_emptyTrashButton, &QPushButton::clicked, this, &TrashDialog::onEmptyTrashClicked);
    connect(m_closeButton, &QPushButton::clicked, this, &QDialog::accept);

    updateButtonStates();
}

void TrashDialog::setTrashNodes(const std::vector<NodeMeta>& nodes) {
    const std::optional<NodeId> previousSelection = selectedNodeId();
    setErrorMessage(QString{});

    m_treeWidget->clear();
    QTreeWidgetItem* itemToReselect = nullptr;

    for (const NodeMeta& node : nodes) {
        if (node.id <= 0) {
            continue;
        }
        auto* item = new QTreeWidgetItem(m_treeWidget);
        item->setText(kColumnTitle, node.title);
        item->setText(kColumnDeletedAt, formatDeletedTimestamp(node.deletedAt));
        item->setData(kColumnTitle, Qt::UserRole, static_cast<qlonglong>(node.id));
        if (previousSelection.has_value() && *previousSelection == node.id) {
            itemToReselect = item;
        }
    }

    if (itemToReselect != nullptr) {
        m_treeWidget->setCurrentItem(itemToReselect);
    }

    const int count = itemCount();
    if (count == 0) {
        m_statusLabel->setText(QStringLiteral("Trash is empty."));
    } else if (count == 1) {
        m_statusLabel->setText(QStringLiteral("1 item in trash."));
    } else {
        m_statusLabel->setText(QStringLiteral("%1 items in trash.").arg(count));
    }

    updateButtonStates();
}

void TrashDialog::setConfirmationCallback(ConfirmationCallback callback) {
    m_confirmationCallback = std::move(callback);
}

void TrashDialog::setErrorMessage(const QString& message) {
    m_errorLabel->setText(message);
    m_errorLabel->setVisible(!message.isEmpty());
}

std::optional<NodeId> TrashDialog::selectedNodeId() const {
    const QList<QTreeWidgetItem*> selected = m_treeWidget->selectedItems();
    if (selected.isEmpty() || selected.first() == nullptr) {
        return std::nullopt;
    }
    bool ok = false;
    const qlonglong rawId = selected.first()->data(kColumnTitle, Qt::UserRole).toLongLong(&ok);
    if (!ok || rawId <= 0) {
        return std::nullopt;
    }
    return static_cast<NodeId>(rawId);
}

int TrashDialog::itemCount() const noexcept {
    return m_treeWidget->topLevelItemCount();
}

void TrashDialog::onRestoreClicked() {
    const std::optional<NodeId> id = selectedNodeId();
    if (!id.has_value()) {
        return;
    }
    emit restoreRequested(*id);
}

void TrashDialog::onDeletePermanentlyClicked() {
    const std::optional<NodeId> id = selectedNodeId();
    if (!id.has_value()) {
        return;
    }
    const QString title = selectedNodeTitle();
    const bool confirmed =
        confirmAction(QStringLiteral("Delete Permanently"),
                      QStringLiteral("Permanently delete \"%1\" and all its subnodes?").arg(title));
    if (confirmed) {
        emit deletePermanentlyRequested(*id);
    }
}

void TrashDialog::onEmptyTrashClicked() {
    if (itemCount() == 0) {
        return;
    }
    const bool confirmed = confirmAction(
        QStringLiteral("Empty Trash"),
        QStringLiteral("Permanently delete all %1 item(s) in the trash?").arg(itemCount()));
    if (confirmed) {
        emit emptyTrashRequested();
    }
}

void TrashDialog::updateButtonStates() {
    const bool hasSelection = selectedNodeId().has_value();
    const bool hasItems = itemCount() > 0;
    m_restoreButton->setEnabled(hasSelection);
    m_deletePermanentlyButton->setEnabled(hasSelection);
    m_emptyTrashButton->setEnabled(hasItems);
}

bool TrashDialog::confirmAction(const QString& title, const QString& message) {
    if (m_confirmationCallback) {
        return m_confirmationCallback(title, message);
    }
    const QMessageBox::StandardButton choice = QMessageBox::warning(
        this, title, message, QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    return choice == QMessageBox::Yes;
}

QString TrashDialog::selectedNodeTitle() const {
    const QList<QTreeWidgetItem*> selected = m_treeWidget->selectedItems();
    if (selected.isEmpty() || selected.first() == nullptr) {
        return {};
    }
    return selected.first()->text(kColumnTitle);
}

} // namespace ste
