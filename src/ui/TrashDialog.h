#pragma once

#include "utils/Types.h"

#include <QDialog>
#include <QString>

#include <functional>
#include <optional>
#include <vector>

class QLabel;
class QPushButton;
class QTreeWidget;

namespace ste {

// Modal dialog for managing soft-deleted nodes (FR-12).
class TrashDialog : public QDialog {
    Q_OBJECT

public:
    using ConfirmationCallback = std::function<bool(const QString& title, const QString& message)>;

    explicit TrashDialog(QWidget* parent = nullptr);

    void setTrashNodes(const std::vector<NodeMeta>& nodes);
    void setConfirmationCallback(ConfirmationCallback callback);
    void setErrorMessage(const QString& message);
    std::optional<NodeId> selectedNodeId() const;
    int itemCount() const noexcept;

signals:
    void restoreRequested(ste::NodeId id);
    void deletePermanentlyRequested(ste::NodeId id);
    void emptyTrashRequested();

private slots:
    void onRestoreClicked();
    void onDeletePermanentlyClicked();
    void onEmptyTrashClicked();
    void updateButtonStates();

private:
    bool confirmAction(const QString& title, const QString& message);
    QString selectedNodeTitle() const;

    QLabel* m_statusLabel = nullptr;
    QLabel* m_errorLabel = nullptr;
    QTreeWidget* m_treeWidget = nullptr;
    QPushButton* m_restoreButton = nullptr;
    QPushButton* m_deletePermanentlyButton = nullptr;
    QPushButton* m_emptyTrashButton = nullptr;
    QPushButton* m_closeButton = nullptr;
    ConfirmationCallback m_confirmationCallback;
};

} // namespace ste
