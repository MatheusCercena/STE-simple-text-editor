#pragma once

#include <QToolBar>

class QAction;
class QMenu;
class QToolButton;
class QWidget;

namespace ste {

class MainToolbar : public QToolBar {
    Q_OBJECT

public:
    explicit MainToolbar(QWidget* parent = nullptr);

    QToolButton* hamburgerButton() const noexcept;
    QMenu* hamburgerMenu() const noexcept;
    QToolButton* pinButton() const noexcept;

    QAction* newFileAction() const noexcept;
    QAction* openFileAction() const noexcept;
    QAction* saveFileAction() const noexcept;
    QAction* saveAsAction() const noexcept;
    QAction* exportPdfAction() const noexcept;
    QAction* exportDatabaseAction() const noexcept;
    QAction* trashAction() const noexcept;
    QAction* settingsAction() const noexcept;

    bool isPinned() const noexcept;
    void setPinned(bool pinned);

signals:
    void newFileRequested();
    void openFileRequested();
    void saveFileRequested();
    void saveAsRequested();
    void exportPdfRequested();
    void exportDatabaseRequested();
    void trashRequested();
    void settingsRequested();
    void pinToggled(bool pinned);

private:
    void updatePinButtonVisuals(bool pinned);

    QToolButton* m_hamburgerButton = nullptr;
    QMenu* m_hamburgerMenu = nullptr;
    QToolButton* m_pinButton = nullptr;

    QAction* m_newFileAction = nullptr;
    QAction* m_openFileAction = nullptr;
    QAction* m_saveFileAction = nullptr;
    QAction* m_saveAsAction = nullptr;
    QAction* m_exportPdfAction = nullptr;
    QAction* m_exportDatabaseAction = nullptr;
    QAction* m_trashAction = nullptr;
    QAction* m_settingsAction = nullptr;
};

} // namespace ste
