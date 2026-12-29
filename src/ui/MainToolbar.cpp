#include "ui/MainToolbar.h"

#include <QAction>
#include <QColor>
#include <QIcon>
#include <QMenu>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPixmap>
#include <QSignalBlocker>
#include <QSize>
#include <QSizePolicy>
#include <QString>
#include <QToolButton>
#include <QWidget>

namespace ste {

namespace {

constexpr int kToolbarHeight = 36;
constexpr int kIconLogicalSize = 16;

QIcon makeHamburgerIcon() {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    QPen pen(QColor(Qt::white));
    pen.setWidthF(1.6);
    pen.setCapStyle(Qt::RoundCap);
    painter.setPen(pen);

    painter.drawLine(QPointF(2.5, 4.0), QPointF(13.5, 4.0));
    painter.drawLine(QPointF(2.5, 8.0), QPointF(13.5, 8.0));
    painter.drawLine(QPointF(2.5, 12.0), QPointF(13.5, 12.0));

    return QIcon(pixmap);
}

QIcon makePinIcon() {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(QColor(Qt::white));
    pen.setWidthF(1.4);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);

    // Simple minimalist pushpin silhouette (no external asset dependency).
    painter.drawLine(QPointF(5.0, 3.0), QPointF(11.0, 3.0));
    painter.drawLine(QPointF(6.2, 3.0), QPointF(5.5, 8.5));
    painter.drawLine(QPointF(9.8, 3.0), QPointF(10.5, 8.5));
    painter.drawLine(QPointF(3.5, 8.5), QPointF(12.5, 8.5));
    painter.drawLine(QPointF(8.0, 8.5), QPointF(8.0, 13.5));

    return QIcon(pixmap);
}

} // namespace

MainToolbar::MainToolbar(QWidget* parent) : QToolBar(QStringLiteral("Main Toolbar"), parent) {
    setObjectName(QStringLiteral("mainToolbar"));
    setMovable(false);
    setFloatable(false);
    setAllowedAreas(Qt::TopToolBarArea);
    setContextMenuPolicy(Qt::PreventContextMenu);
    setIconSize(QSize(kIconLogicalSize, kIconLogicalSize));
    setFixedHeight(kToolbarHeight);

    QPalette darkPalette = palette();
    darkPalette.setColor(QPalette::Window, QColor(Qt::black));
    darkPalette.setColor(QPalette::Base, QColor(Qt::black));
    darkPalette.setColor(QPalette::Button, QColor(Qt::black));
    darkPalette.setColor(QPalette::WindowText, QColor(Qt::white));
    darkPalette.setColor(QPalette::ButtonText, QColor(Qt::white));
    darkPalette.setColor(QPalette::Text, QColor(Qt::white));
    darkPalette.setColor(QPalette::Highlight, QColor(0x22, 0x22, 0x22));
    darkPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    setPalette(darkPalette);
    setAutoFillBackground(true);

    setStyleSheet(
        QStringLiteral("QToolBar#mainToolbar {"
                       "  background-color: #000000;"
                       "  border: none;"
                       "  border-bottom: 1px solid #1F1F1F;"
                       "  spacing: 4px;"
                       "  padding: 2px 6px;"
                       "}"
                       "QToolBar#mainToolbar QToolButton {"
                       "  background-color: #000000;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid transparent;"
                       "  border-radius: 3px;"
                       "  padding: 4px;"
                       "}"
                       "QToolBar#mainToolbar QToolButton:hover {"
                       "  background-color: #1A1A1A;"
                       "  border-color: #2A2A2A;"
                       "}"
                       "QToolBar#mainToolbar QToolButton:pressed,"
                       "QToolBar#mainToolbar QToolButton:checked {"
                       "  background-color: #222222;"
                       "  border-color: #3A3A3A;"
                       "}"
                       "QToolBar#mainToolbar QToolButton#hamburgerButton::menu-indicator {"
                       "  image: none;"
                       "  width: 0px;"
                       "}"
                       "QMenu#hamburgerMenu {"
                       "  background-color: #0D0D0D;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid #2A2A2A;"
                       "}"
                       "QMenu#hamburgerMenu::item { padding: 5px 16px; }"
                       "QMenu#hamburgerMenu::item:selected { background-color: #222222; }"
                       "QMenu#hamburgerMenu::item:disabled { color: #666666; }"
                       "QMenu#hamburgerMenu::separator {"
                       "  height: 1px;"
                       "  background-color: #222222;"
                       "  margin: 4px 8px;"
                       "}"));

    // Hamburger menu as the first button on the left (FR-02).
    m_hamburgerMenu = new QMenu(this);
    m_hamburgerMenu->setObjectName(QStringLiteral("hamburgerMenu"));
    m_hamburgerMenu->setPalette(darkPalette);

    m_newFileAction = m_hamburgerMenu->addAction(QStringLiteral("New File"));
    m_newFileAction->setObjectName(QStringLiteral("newFileAction"));
    connect(m_newFileAction, &QAction::triggered, this, &MainToolbar::newFileRequested);

    m_openFileAction = m_hamburgerMenu->addAction(QStringLiteral("Open File"));
    m_openFileAction->setObjectName(QStringLiteral("openFileAction"));
    connect(m_openFileAction, &QAction::triggered, this, &MainToolbar::openFileRequested);

    m_saveFileAction = m_hamburgerMenu->addAction(QStringLiteral("Save File"));
    m_saveFileAction->setObjectName(QStringLiteral("saveFileAction"));
    connect(m_saveFileAction, &QAction::triggered, this, &MainToolbar::saveFileRequested);

    m_saveAsAction = m_hamburgerMenu->addAction(QStringLiteral("Save As"));
    m_saveAsAction->setObjectName(QStringLiteral("saveAsAction"));
    connect(m_saveAsAction, &QAction::triggered, this, &MainToolbar::saveAsRequested);

    m_hamburgerMenu->addSeparator();

    m_exportPdfAction = m_hamburgerMenu->addAction(QStringLiteral("Export Page to PDF"));
    m_exportPdfAction->setObjectName(QStringLiteral("exportPdfAction"));
    connect(m_exportPdfAction, &QAction::triggered, this, &MainToolbar::exportPdfRequested);

    m_exportDatabaseAction = m_hamburgerMenu->addAction(QStringLiteral("Export Database (.db)"));
    m_exportDatabaseAction->setObjectName(QStringLiteral("exportDatabaseAction"));
    connect(m_exportDatabaseAction, &QAction::triggered, this,
            &MainToolbar::exportDatabaseRequested);

    m_hamburgerMenu->addSeparator();

    m_trashAction = m_hamburgerMenu->addAction(QStringLiteral("Trash"));
    m_trashAction->setObjectName(QStringLiteral("trashAction"));
    connect(m_trashAction, &QAction::triggered, this, &MainToolbar::trashRequested);

    m_settingsAction = m_hamburgerMenu->addAction(QStringLiteral("Settings"));
    m_settingsAction->setObjectName(QStringLiteral("settingsAction"));
    connect(m_settingsAction, &QAction::triggered, this, &MainToolbar::settingsRequested);

    m_hamburgerButton = new QToolButton(this);
    m_hamburgerButton->setObjectName(QStringLiteral("hamburgerButton"));
    m_hamburgerButton->setIcon(makeHamburgerIcon());
    m_hamburgerButton->setToolTip(QStringLiteral("Menu"));
    m_hamburgerButton->setAccessibleName(QStringLiteral("Menu"));
    m_hamburgerButton->setPopupMode(QToolButton::InstantPopup);
    m_hamburgerButton->setMenu(m_hamburgerMenu);
    m_hamburgerButton->setAutoRaise(true);
    addWidget(m_hamburgerButton);

    // Expanding spacer keeps the pin/unpin button aligned to the right edge when space allows
    // while shrinking cleanly to zero before native QToolBar overflow activates (FR-06).
    auto* spacer = new QWidget(this);
    spacer->setObjectName(QStringLiteral("toolbarSpacer"));
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    spacer->setMinimumWidth(0);
    addWidget(spacer);

    // Pin/unpin toggle button (FR-05).
    m_pinButton = new QToolButton(this);
    m_pinButton->setObjectName(QStringLiteral("pinButton"));
    m_pinButton->setIcon(makePinIcon());
    m_pinButton->setCheckable(true);
    m_pinButton->setChecked(true);
    m_pinButton->setAutoRaise(true);
    m_pinButton->setAccessibleName(QStringLiteral("Pin toolbar"));
    updatePinButtonVisuals(true);
    connect(m_pinButton, &QToolButton::toggled, this, [this](bool pinned) {
        updatePinButtonVisuals(pinned);
        emit pinToggled(pinned);
    });
    addWidget(m_pinButton);
}

QToolButton* MainToolbar::hamburgerButton() const noexcept {
    return m_hamburgerButton;
}

QMenu* MainToolbar::hamburgerMenu() const noexcept {
    return m_hamburgerMenu;
}

QToolButton* MainToolbar::pinButton() const noexcept {
    return m_pinButton;
}

QAction* MainToolbar::newFileAction() const noexcept {
    return m_newFileAction;
}

QAction* MainToolbar::openFileAction() const noexcept {
    return m_openFileAction;
}

QAction* MainToolbar::saveFileAction() const noexcept {
    return m_saveFileAction;
}

QAction* MainToolbar::saveAsAction() const noexcept {
    return m_saveAsAction;
}

QAction* MainToolbar::exportPdfAction() const noexcept {
    return m_exportPdfAction;
}

QAction* MainToolbar::exportDatabaseAction() const noexcept {
    return m_exportDatabaseAction;
}

QAction* MainToolbar::trashAction() const noexcept {
    return m_trashAction;
}

QAction* MainToolbar::settingsAction() const noexcept {
    return m_settingsAction;
}

bool MainToolbar::isPinned() const noexcept {
    return m_pinButton != nullptr && m_pinButton->isChecked();
}

void MainToolbar::setPinned(bool pinned) {
    if (m_pinButton == nullptr) {
        return;
    }
    const QSignalBlocker blocker(m_pinButton);
    m_pinButton->setChecked(pinned);
    updatePinButtonVisuals(pinned);
}

void MainToolbar::updatePinButtonVisuals(bool pinned) {
    if (m_pinButton == nullptr) {
        return;
    }
    m_pinButton->setToolTip(pinned ? QStringLiteral("Hide toolbar (unpin)")
                                   : QStringLiteral("Show toolbar (pin)"));
}

} // namespace ste
