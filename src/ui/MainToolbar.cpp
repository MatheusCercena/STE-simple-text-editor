#include "ui/MainToolbar.h"

#include <QAction>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QLabel>
#include <QMenu>
#include <QPalette>
#include <QSignalBlocker>
#include <QSize>
#include <QSizePolicy>
#include <QString>
#include <QToolButton>
#include <QWidget>
#include <QtGlobal>

namespace ste {

namespace {

constexpr int kToolbarHeight = 36;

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
                       "  spacing: 2px;"
                       "  padding: 2px 4px;"
                       "}"
                       "QToolBar#mainToolbar::separator {"
                       "  background-color: #1F1F1F;"
                       "  width: 1px;"
                       "  margin: 6px 4px;"
                       "}"
                       "QToolBar#mainToolbar QToolButton {"
                       "  background-color: #000000;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid transparent;"
                       "  border-radius: 3px;"
                       "  padding: 2px;"
                       "  font-size: 11px;"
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
                       "QToolBar#mainToolbar QToolButton:disabled {"
                       "  color: #555555;"
                       "}"
                       "QToolBar#mainToolbar QToolButton#hamburgerButton::menu-indicator,"
                       "QToolBar#mainToolbar QToolButton#specialCharButton::menu-indicator {"
                       "  image: none;"
                       "  width: 0px;"
                       "}"
                       "QToolBar#mainToolbar QToolButton#listButton {"
                       "  padding: 2px 15px 2px 4px;"
                       "}"
                       "QToolBar#mainToolbar QToolButton#listButton::menu-button {"
                       "  border: none;"
                       "  border-left: 1px solid #2A2A2A;"
                       "  width: 14px;"
                       "  subcontrol-origin: border;"
                       "  subcontrol-position: top right;"
                       "}"
                       "QToolBar#mainToolbar QToolButton#listButton::menu-button:hover {"
                       "  background-color: #1A1A1A;"
                       "}"
                       "QToolBar#mainToolbar QComboBox {"
                       "  background-color: #0D0D0D;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid #2A2A2A;"
                       "  border-radius: 3px;"
                       "  padding: 1px 4px;"
                       "  font-size: 11px;"
                       "  min-height: 20px;"
                       "}"
                       "QToolBar#mainToolbar QComboBox:hover {"
                       "  border-color: #3A3A3A;"
                       "}"
                       "QToolBar#mainToolbar QComboBox QAbstractItemView {"
                       "  background-color: #0D0D0D;"
                       "  color: #FFFFFF;"
                       "  selection-background-color: #222222;"
                       "  selection-color: #FFFFFF;"
                       "  border: 1px solid #2A2A2A;"
                       "}"
                       "QMenu#hamburgerMenu, QMenu#listMenu {"
                       "  background-color: #0D0D0D;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid #2A2A2A;"
                       "}"
                       "QMenu#hamburgerMenu::item, QMenu#listMenu::item { padding: 5px 16px; }"
                       "QMenu#hamburgerMenu::item:selected, QMenu#listMenu::item:selected {"
                       "  background-color: #222222;"
                       "}"
                       "QMenu#hamburgerMenu::item:disabled { color: #666666; }"
                       "QMenu#hamburgerMenu::separator, QMenu#listMenu::separator {"
                       "  height: 1px;"
                       "  background-color: #222222;"
                       "  margin: 4px 8px;"
                       "}"
                       "QMenu#specialCharMenu {"
                       "  background-color: #000000;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid #2A2A2A;"
                       "  padding: 0px;"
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

    m_hamburgerButton = makeIconButton(this, QStringLiteral("hamburgerButton"), makeHamburgerIcon(),
                                       QStringLiteral("Menu"));
    m_hamburgerButton->setPopupMode(QToolButton::InstantPopup);
    m_hamburgerButton->setMenu(m_hamburgerMenu);
    addWidget(m_hamburgerButton);

    addSeparator();
    buildBasicSection();
    addSeparator();
    buildTypographySection();
    addSeparator();
    buildCharacterStyleSection();
    addSeparator();
    buildParagraphSection();
    addSeparator();
    buildListSection();
    addSeparator();
    buildSpecialCharSection();
    addSeparator();
    buildZoomSection();

    // Expanding spacer keeps the save status indicator and pin/unpin button aligned to the
    // right edge when space allows while shrinking cleanly to zero before native QToolBar
    // overflow activates (FR-06, FR-07).
    auto* spacer = new QWidget(this);
    spacer->setObjectName(QStringLiteral("toolbarSpacer"));
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    spacer->setMinimumWidth(0);
    addWidget(spacer);

    // Discreet save status indicator (FR-07).
    m_saveStatusLabel = new QLabel(this);
    m_saveStatusLabel->setObjectName(QStringLiteral("saveStatusLabel"));
    m_saveStatusLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_saveStatusLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    m_saveStatusLabel->setAccessibleName(QStringLiteral("Save status"));
    setSaveStatus(SessionController::SaveState::Clean);
    addWidget(m_saveStatusLabel);

    // Pin/unpin toggle button (FR-05).
    m_pinButton = makeIconButton(this, QStringLiteral("pinButton"), makePinIcon(),
                                 QStringLiteral("Pin toolbar"), true);
    m_pinButton->setChecked(true);
    updatePinButtonVisuals(true);
    connect(m_pinButton, &QToolButton::toggled, this, [this](bool pinned) {
        updatePinButtonVisuals(pinned);
        emit pinToggled(pinned);
    });
    addWidget(m_pinButton);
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

void MainToolbar::setZoomPercent(int percent) {
    if (m_zoomResetButton != nullptr) {
        m_zoomResetButton->setText(QStringLiteral("%1%").arg(percent));
    }
    if (m_zoomOutButton != nullptr) {
        m_zoomOutButton->setEnabled(percent > kMinZoomPercent);
    }
    if (m_zoomInButton != nullptr) {
        m_zoomInButton->setEnabled(percent < kMaxZoomPercent);
    }
}

void MainToolbar::syncFormatState(const EditorFormatState& state) {
    {
        const QSignalBlocker b(m_fontComboBox);
        if (const int idx = m_fontComboBox->findData(static_cast<int>(state.fontCategory));
            idx >= 0) {
            m_fontComboBox->setCurrentIndex(idx);
        }
    }
    {
        const QSignalBlocker b(m_fontSizeComboBox);
        int idx = m_fontSizeComboBox->findData(state.fontPointSize);
        if (idx < 0) {
            // Select the closest preset without mutating the curated dropdown list.
            int bestDiff = 9999;
            for (int i = 0; i < m_fontSizeComboBox->count(); ++i) {
                const int diff =
                    qAbs(m_fontSizeComboBox->itemData(i).toInt() - state.fontPointSize);
                if (diff < bestDiff) {
                    bestDiff = diff;
                    idx = i;
                }
            }
        }
        if (idx >= 0) {
            m_fontSizeComboBox->setCurrentIndex(idx);
        }
    }
    {
        const QSignalBlocker b(m_headingComboBox);
        if (const int idx = m_headingComboBox->findData(state.headingLevel); idx >= 0) {
            m_headingComboBox->setCurrentIndex(idx);
        }
    }

    {
        const QSignalBlocker b(m_boldButton);
        m_boldButton->setChecked(state.bold);
    }
    {
        const QSignalBlocker b(m_italicButton);
        m_italicButton->setChecked(state.italic);
    }
    {
        const QSignalBlocker b(m_underlineButton);
        m_underlineButton->setChecked(state.underline);
    }

    updateColorButtonIcons(state.textColor, state.highlightColor);

    {
        const QSignalBlocker b1(m_alignLeftButton);
        const QSignalBlocker b2(m_alignCenterButton);
        const QSignalBlocker b3(m_alignRightButton);
        const QSignalBlocker b4(m_alignJustifyButton);
        m_alignLeftButton->setChecked(state.alignment == Qt::AlignLeft);
        m_alignCenterButton->setChecked(state.alignment == Qt::AlignHCenter);
        m_alignRightButton->setChecked(state.alignment == Qt::AlignRight);
        m_alignJustifyButton->setChecked(state.alignment == Qt::AlignJustify);
    }

    {
        const QSignalBlocker bList(m_listButton);
        const QSignalBlocker bBullet(m_bulletListAction);
        const QSignalBlocker bArrow(m_arrowListAction);
        const QSignalBlocker bNum(m_numberedListAction);
        m_listButton->setChecked(state.listStyle != EditorListStyle::None);
        m_bulletListAction->setChecked(state.listStyle == EditorListStyle::Bullet);
        m_arrowListAction->setChecked(state.listStyle == EditorListStyle::Arrow);
        m_numberedListAction->setChecked(state.listStyle == EditorListStyle::Numbered);
        if (state.listStyle != EditorListStyle::None) {
            m_lastListStyle = state.listStyle;
        }
    }

    m_cutButton->setEnabled(state.hasSelection);
    m_copyButton->setEnabled(state.hasSelection);
    m_undoButton->setEnabled(state.canUndo);
    m_redoButton->setEnabled(state.canRedo);
    m_toggleCaseButton->setEnabled(state.hasSelection);
    m_decreaseIndentButton->setEnabled(state.indent > 0);

    setZoomPercent(state.zoomPercent);
}

void MainToolbar::setSaveStatus(SessionController::SaveState state, const QDateTime& timestamp,
                                const QString& errorMessage) {
    if (m_saveStatusLabel == nullptr) {
        return;
    }

    QString text;
    QString toolTip;
    QString accessibleName;
    QString colorHex = QStringLiteral("#666666");
    QString padding = QStringLiteral("0px");

    switch (state) {
    case SessionController::SaveState::Clean:
        accessibleName = QStringLiteral("Save status: clean");
        break;
    case SessionController::SaveState::Dirty:
        text = QStringLiteral("Unsaved");
        toolTip = QStringLiteral("Pending changes");
        accessibleName = QStringLiteral("Save status: unsaved changes");
        colorHex = QStringLiteral("#D4A72C");
        padding = QStringLiteral("0px 6px");
        break;
    case SessionController::SaveState::Saving:
        text = QStringLiteral("Saving...");
        toolTip = QStringLiteral("Saving changes...");
        accessibleName = QStringLiteral("Save status: saving");
        colorHex = QStringLiteral("#AAAAAA");
        padding = QStringLiteral("0px 6px");
        break;
    case SessionController::SaveState::Saved:
        if (timestamp.isValid()) {
            const QString timeStr = timestamp.toLocalTime().toString(QStringLiteral("HH:mm:ss"));
            text = QStringLiteral("Saved %1").arg(timeStr);
            toolTip = QStringLiteral("Last saved at %1").arg(timeStr);
        } else {
            text = QStringLiteral("Saved");
            toolTip = QStringLiteral("All changes saved");
        }
        accessibleName = QStringLiteral("Save status: saved");
        colorHex = QStringLiteral("#7A7A7A");
        padding = QStringLiteral("0px 6px");
        break;
    case SessionController::SaveState::Error:
        text = QStringLiteral("Save error");
        toolTip = errorMessage.isEmpty() ? QStringLiteral("Failed to save changes")
                                         : QStringLiteral("Save error: %1").arg(errorMessage);
        accessibleName = QStringLiteral("Save status: error");
        colorHex = QStringLiteral("#E05252");
        padding = QStringLiteral("0px 6px");
        break;
    }

    m_saveStatusLabel->setText(text);
    m_saveStatusLabel->setToolTip(toolTip);
    m_saveStatusLabel->setAccessibleName(accessibleName);
    m_saveStatusLabel->setStyleSheet(QStringLiteral("QLabel#saveStatusLabel {"
                                                    "  color: %1;"
                                                    "  background: transparent;"
                                                    "  border: none;"
                                                    "  font-size: 10px;"
                                                    "  padding: %2;"
                                                    "}")
                                         .arg(colorHex, padding));
}

void MainToolbar::updatePinButtonVisuals(bool pinned) {
    if (m_pinButton == nullptr) {
        return;
    }
    m_pinButton->setToolTip(pinned ? QStringLiteral("Hide toolbar (unpin)")
                                   : QStringLiteral("Show toolbar (pin)"));
}

void MainToolbar::updateColorButtonIcons(const QColor& textColor, const QColor& highlightColor) {
    if (m_textColorButton != nullptr) {
        m_textColorButton->setIcon(makeTextColorIcon(textColor));
    }
    if (m_highlightColorButton != nullptr) {
        m_highlightColorButton->setIcon(makeHighlightColorIcon(highlightColor));
    }
}

} // namespace ste
