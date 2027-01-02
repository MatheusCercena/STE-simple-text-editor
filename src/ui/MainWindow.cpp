#include "ui/MainWindow.h"

#include "app/AppConfig.h"
#include "app/SessionController.h"
#include "persistence/DatabaseWorker.h"
#include "services/SpellChecker.h"
#include "ui/MainToolbar.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "ui/SidebarWidget.h"
#include "ui/TrashDialog.h"

#include <QApplication>
#include <QCloseEvent>
#include <QColor>
#include <QColorDialog>
#include <QDir>
#include <QEvent>
#include <QEventLoop>
#include <QFileInfo>
#include <QIcon>
#include <QKeySequence>
#include <QMessageBox>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPixmap>
#include <QPixmapCache>
#include <QPoint>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QShortcut>
#include <QShowEvent>
#include <QSize>
#include <QSplitter>
#include <QString>
#include <QTimer>
#include <QToolButton>
#include <QWidget>
#include <QWindowStateChangeEvent>

#include <algorithm>
#include <utility>

namespace ste {

namespace {
constexpr const char* kAppDisplayName = "Simple Text Editor";
constexpr int kDefaultWindowWidth = 1024;
constexpr int kDefaultWindowHeight = 640;
constexpr int kDefaultSidebarWidth = 260;
constexpr int kRevealButtonSize = 24;
constexpr int kRevealButtonMargin = 6;
constexpr int kSidebarToggleSize = 24;
constexpr int kSidebarToggleMargin = 4;
constexpr int kSidebarAutoHideWidthPx = 400;
constexpr int kCloseFlushTimeoutMs = 2000;
constexpr const char* kVerticalScrollBarStyle =
    "QScrollBar:vertical {"
    "  background-color: #000000;"
    "  width: 10px;"
    "  margin: 0px;"
    "  border: none;"
    "}"
    "QScrollBar::handle:vertical {"
    "  background-color: #484848;"
    "  min-height: 24px;"
    "  border: none;"
    "  border-radius: 2px;"
    "}"
    "QScrollBar::handle:vertical:hover { background-color: #5A5A5A; }"
    "QScrollBar::handle:vertical:pressed { background-color: #666666; }"
    "QScrollBar::add-line:vertical,"
    "QScrollBar::sub-line:vertical {"
    "  height: 0px;"
    "  border: none;"
    "  background: none;"
    "}"
    "QScrollBar::add-page:vertical,"
    "QScrollBar::sub-page:vertical { background-color: #000000; }";

QIcon makeSidebarToggleIcon(bool pointLeft) {
    constexpr int kIconSize = 18;
    QPixmap pixmap(kIconSize, kIconSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(QColor(Qt::white));
    pen.setWidthF(1.8);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);

    if (pointLeft) {
        pen.setColor(QColor(255, 255, 255, 180));
        painter.setPen(pen);
        painter.drawLine(QPointF(11.5, 4.0), QPointF(6.0, 9.0));
        painter.drawLine(QPointF(6.0, 9.0), QPointF(11.5, 14.0));
    } else {
        pen.setColor(QColor(255, 255, 255, 180));
        painter.setPen(pen);
        painter.drawLine(QPointF(6.5, 4.0), QPointF(12.0, 9.0));
        painter.drawLine(QPointF(12.0, 9.0), QPointF(6.5, 14.0));
    }
    return QIcon(pixmap);
}

QIcon makeRevealToolbarIcon() {
    constexpr int kIconSize = 14;
    QPixmap pixmap(kIconSize, kIconSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(QColor(Qt::white));
    pen.setWidthF(1.5);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);

    // Subtle downward chevron signaling toolbar reveal.
    painter.drawLine(QPointF(3.0, 5.0), QPointF(7.0, 9.0));
    painter.drawLine(QPointF(7.0, 9.0), QPointF(11.0, 5.0));

    return QIcon(pixmap);
}
} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    updateWindowTitle();
    resize(kDefaultWindowWidth, kDefaultWindowHeight);
    setAnimated(false);

    // Fixed pure-black theme (#000000) with high-contrast foreground text (FR-04).
    QPalette darkPalette = palette();
    darkPalette.setColor(QPalette::Window, QColor(Qt::black));
    darkPalette.setColor(QPalette::Base, QColor(Qt::black));
    darkPalette.setColor(QPalette::AlternateBase, QColor(0x0D, 0x0D, 0x0D));
    darkPalette.setColor(QPalette::WindowText, QColor(Qt::white));
    darkPalette.setColor(QPalette::Text, QColor(Qt::white));
    darkPalette.setColor(QPalette::Button, QColor(Qt::black));
    darkPalette.setColor(QPalette::ButtonText, QColor(Qt::white));
    darkPalette.setColor(QPalette::Highlight, QColor(0x48, 0x48, 0x48));
    darkPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    setPalette(darkPalette);
    setAutoFillBackground(true);

    // Single top toolbar without any traditional menu bar (FR-01, FR-02, FR-05, FR-08).
    m_mainToolbar = new MainToolbar(this);
    addToolBar(Qt::TopToolBarArea, m_mainToolbar);
    connect(m_mainToolbar, &MainToolbar::saveFileRequested, this, [this]() {
        if (m_sessionController != nullptr) {
            m_sessionController->flushNow();
        }
    });
    connect(m_mainToolbar, &MainToolbar::trashRequested, this, &MainWindow::openTrashDialog);
    connect(m_mainToolbar, &MainToolbar::pinToggled, this, &MainWindow::setToolbarPinned);

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setObjectName(QStringLiteral("mainSplitter"));
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setStyleSheet(QStringLiteral(
        "QSplitter#mainSplitter::handle:horizontal { background-color: #1F1F1F; width: 2px; }"));

    // Left sidebar: upper node tree + hidden-by-default lower heading container (FR-08).
    // Scope stylesheets to leaf containers instead of MainWindow so QStyleSheetStyle does not
    // propagate CSS rule tables across the entire widget hierarchy.
    m_sidebarWidget = new SidebarWidget(m_splitter);
    m_sidebarWidget->setStyleSheet(
        QStringLiteral(
            "QSplitter#sidebarSplitter,"
            "QWidget#headingIndexContainer { background-color: #000000; color: #FFFFFF; border: "
            "none; }"
            "QSplitter#sidebarSplitter::handle:vertical { background-color: #1F1F1F; height: 2px; }"
            "QTreeView#sidebarTreeView {"
            "  background-color: #000000;"
            "  color: #FFFFFF;"
            "  border: none;"
            "  outline: 0;"
            "}"
            "QTreeView#sidebarTreeView::item { padding: 3px 6px; }"
            "QTreeView#sidebarTreeView::item:hover {"
            "  background-color: #242424;"
            "  color: #FFFFFF;"
            "}"
            "QTreeView#sidebarTreeView::item:selected {"
            "  background-color: #484848;"
            "  color: #FFFFFF;"
            "}"
            "QLabel#headingIndexHeader {"
            "  background-color: #000000;"
            "  color: #888888;"
            "  padding: 4px 8px;"
            "  border-bottom: 1px solid #1F1F1F;"
            "  font-weight: bold;"
            "}"
            "QLabel#headingIndexEmptyLabel {"
            "  background-color: #000000;"
            "  color: #666666;"
            "  padding: 6px 8px;"
            "}"
            "QListWidget#headingIndexList {"
            "  background-color: #000000;"
            "  color: #FFFFFF;"
            "  border: none;"
            "  outline: 0;"
            "}"
            "QListWidget#headingIndexList::item:hover {"
            "  background-color: #242424;"
            "  color: #FFFFFF;"
            "}"
            "QListWidget#headingIndexList::item:selected {"
            "  background-color: #484848;"
            "  color: #FFFFFF;"
            "}"
            "QMenu {"
            "  background-color: #0D0D0D;"
            "  color: #FFFFFF;"
            "  border: 1px solid #2A2A2A;"
            "}"
            "QMenu::item:selected { background-color: #222222; }"
            "QMenu::item:disabled { color: #666666; }") +
        QString::fromLatin1(kVerticalScrollBarStyle));
    connect(m_sidebarWidget, &SidebarWidget::addSiblingRequested, this,
            &MainWindow::addSiblingRequested);
    connect(m_sidebarWidget, &SidebarWidget::addChildRequested, this,
            &MainWindow::addChildRequested);
    connect(m_sidebarWidget, &SidebarWidget::renameNodeRequested, this,
            &MainWindow::renameNodeRequested);
    connect(m_sidebarWidget, &SidebarWidget::duplicateNodeRequested, this,
            &MainWindow::duplicateNodeRequested);
    connect(m_sidebarWidget, &SidebarWidget::copyNodeToParentRequested, this,
            &MainWindow::copyNodeToParentRequested);
    connect(m_sidebarWidget, &SidebarWidget::moveNodeRequested, this,
            &MainWindow::moveNodeRequested);
    connect(m_sidebarWidget, &SidebarWidget::moveToTrashRequested, this, [this](NodeId id) {
        handleNodeInvalidated(id);
        emit moveToTrashRequested(id);
    });
    connect(m_sidebarWidget, &SidebarWidget::deletePermanentlyRequested, this, [this](NodeId id) {
        handleNodeInvalidated(id);
        emit deletePermanentlyRequested(id);
    });
    connect(m_sidebarWidget, &SidebarWidget::headingActivated, this, [this](int blockNumber) {
        if (m_noteEditor != nullptr) {
            m_noteEditor->jumpToBlock(blockNumber);
            m_noteEditor->setFocus();
        }
    });

    m_noteEditor = new NoteEditor(m_splitter);
    m_noteEditor->setPasteMode(m_defaultPasteMode);
    m_noteEditor->setPasteNoticeShown(m_pasteNoticeShown);
    m_noteEditor->setFirstPasteNoticeCallback([this]() {
        m_pasteNoticeShown = true;
        if (m_persistLastDatabasePath && m_appConfig != nullptr) {
            m_appConfig->setPasteNoticeShown(true);
        }
        QMessageBox box(this);
        box.setWindowTitle(tr("External Paste Settings"));
        box.setText(tr("You can configure how external rich text is pasted in "
                       "Settings \u2192 Editor:\n\n"
                       "\u2022 Always plain text (default)\n"
                       "\u2022 Always rich text (sanitized)\n"
                       "\u2022 Ask every time\n\n"
                       "This notice is shown only once."));
        box.setStyleSheet(QStringLiteral(
            "QMessageBox { background-color: #000000; color: #FFFFFF; }"
            "QLabel { color: #E0E0E0; }"
            "QPushButton { background-color: #1A1A1A; color: #FFFFFF; border: 1px solid #333333; "
            "padding: 6px 14px; border-radius: 3px; }"
            "QPushButton:hover { background-color: #2A2A2A; }"));
        box.addButton(QMessageBox::Ok);
        box.exec();
    });
    m_noteEditor->setRichPasteConfirmCallback([this]() {
        QMessageBox box(this);
        box.setWindowTitle(tr("Paste Rich Content"));
        box.setText(tr("The clipboard contains formatted rich content.\n"
                       "Do you want to paste with sanitized formatting (and offline images), "
                       "or as plain text?"));
        box.setStyleSheet(QStringLiteral(
            "QMessageBox { background-color: #000000; color: #FFFFFF; }"
            "QLabel { color: #E0E0E0; }"
            "QPushButton { background-color: #1A1A1A; color: #FFFFFF; border: 1px solid #333333; "
            "padding: 6px 14px; border-radius: 3px; }"
            "QPushButton:hover { background-color: #2A2A2A; }"));
        QPushButton* richButton = box.addButton(tr("Paste Rich"), QMessageBox::AcceptRole);
        box.addButton(tr("Paste Plain Text"), QMessageBox::RejectRole);
        box.setDefaultButton(richButton);
        box.exec();
        return box.clickedButton() == richButton;
    });
    m_noteEditor->setStyleSheet(
        QStringLiteral(
            "QTextEdit#noteEditor { background-color: #000000; color: #FFFFFF; border: none; }"
            "QMenu {"
            "  background-color: #0D0D0D;"
            "  color: #FFFFFF;"
            "  border: 1px solid #2A2A2A;"
            "}"
            "QMenu::item:selected { background-color: #222222; }"
            "QMenu::item:disabled { color: #666666; }") +
        QString::fromLatin1(kVerticalScrollBarStyle));
    m_sessionController = new SessionController(nullptr, this);

    m_splitter->addWidget(m_sidebarWidget);
    m_splitter->addWidget(m_noteEditor);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({kDefaultSidebarWidth, kDefaultWindowWidth - kDefaultSidebarWidth});

    setCentralWidget(m_splitter);

    // Discreet corner button shown only when the toolbar is unpinned/hidden (FR-05).
    m_toolbarRevealButton = new QToolButton(this);
    m_toolbarRevealButton->setObjectName(QStringLiteral("toolbarRevealButton"));
    m_toolbarRevealButton->setStyleSheet(QStringLiteral("QToolButton#toolbarRevealButton {"
                                                        "  background-color: #0D0D0D;"
                                                        "  color: #FFFFFF;"
                                                        "  border: 1px solid #2A2A2A;"
                                                        "  border-radius: 3px;"
                                                        "}"
                                                        "QToolButton#toolbarRevealButton:hover {"
                                                        "  background-color: #222222;"
                                                        "  border-color: #444444;"
                                                        "}"));
    m_toolbarRevealButton->setIcon(makeRevealToolbarIcon());
    m_toolbarRevealButton->setIconSize(QSize(14, 14));
    m_toolbarRevealButton->setFixedSize(kRevealButtonSize, kRevealButtonSize);
    m_toolbarRevealButton->setToolTip(QStringLiteral("Show toolbar"));
    m_toolbarRevealButton->setAccessibleName(QStringLiteral("Show toolbar"));
    m_toolbarRevealButton->setVisible(false);
    connect(m_toolbarRevealButton, &QToolButton::clicked, this,
            [this]() { setToolbarPinned(true); });
    updateRevealButtonGeometry();

    // Square overlay sidebar toggle button positioned at the top-right of the sidebar
    // when open, or the top-left of the editor when closed (zero animation).
    m_sidebarToggleButton = new QToolButton(this);
    m_sidebarToggleButton->setObjectName(QStringLiteral("sidebarToggleButton"));
    m_sidebarToggleButton->setStyleSheet(QStringLiteral("QToolButton#sidebarToggleButton {"
                                                        "  background-color: rgba(13, 13, 13, 210);"
                                                        "  color: #FFFFFF;"
                                                        "  border: 1px solid #2A2A2A;"
                                                        "  border-radius: 3px;"
                                                        "}"
                                                        "QToolButton#sidebarToggleButton:hover {"
                                                        "  background-color: #222222;"
                                                        "  border-color: #444444;"
                                                        "}"));
    m_sidebarToggleButton->setAttribute(Qt::WA_StyledBackground, true);
    m_sidebarToggleButton->setIconSize(QSize(14, 14));
    m_sidebarToggleButton->setFixedSize(kSidebarToggleSize, kSidebarToggleSize);
    m_sidebarToggleButton->setVisible(true);
    updateSidebarToggleIcon();
    connect(m_sidebarToggleButton, &QToolButton::clicked, this,
            [this]() { setSidebarVisible(!m_sidebarVisible); });
    connect(m_splitter, &QSplitter::splitterMoved, this,
            [this](int, int) { updateSidebarToggleGeometry(); });
    m_splitter->installEventFilter(this);
    m_sidebarWidget->installEventFilter(this);
    m_noteEditor->installEventFilter(this);
    updateSidebarToggleGeometry();

    // Lock minimum window width based on the toolbar's market-standard minimum usable button size.
    setMinimumWidth(m_mainToolbar->minimumUsableWidth());

    // Debounced minimize timer to unload spell-checker RAM after 10s of hibernation (NFR-17).
    m_spellMinimizeUnloadTimer = new QTimer(this);
    m_spellMinimizeUnloadTimer->setSingleShot(true);
    m_spellMinimizeUnloadTimer->setInterval(kMinimizeSpellUnloadDelayMs);
    connect(m_spellMinimizeUnloadTimer, &QTimer::timeout, this, [this]() {
        if (!windowState().testFlag(Qt::WindowMinimized) || m_noteEditor == nullptr ||
            !m_noteEditor->isSpellCheckEnabled()) {
            return;
        }
        if (SpellChecker* checker = m_noteEditor->spellChecker();
            checker != nullptr && checker->isDictionaryLoaded()) {
            checker->unloadDictionary();
        }
    });

    wireToolbarToEditor();
    wireSessionController();
    m_mainToolbar->syncFormatState(m_noteEditor->currentFormatState());
}

MainWindow::MainWindow(const AppPaths& paths, AppConfig* config, QWidget* parent)
    : MainWindow(parent) {
    m_appPaths = paths;
    m_appConfig = config;
    if (m_appConfig != nullptr && m_noteEditor != nullptr) {
        m_defaultPasteMode = m_appConfig->defaultPasteMode();
        m_pasteNoticeShown = m_appConfig->pasteNoticeShown();
        m_noteEditor->setPasteMode(m_defaultPasteMode);
        m_noteEditor->setPasteNoticeShown(m_pasteNoticeShown);
    }
}

MainWindow::~MainWindow() {
    clearCachedDocuments();
}

void MainWindow::updateWindowTitle() {
    const QString appLabel = QStringLiteral("%1 %2").arg(QString::fromUtf8(kAppDisplayName),
                                                         QString::fromUtf8(STE_APP_VERSION));
    if (m_activeDbPath.isEmpty()) {
        setWindowTitle(appLabel);
        return;
    }

    const QFileInfo fileInfo(m_activeDbPath);
    const QString fileName = fileInfo.fileName();
    const QString dirPath = QDir::toNativeSeparators(fileInfo.absolutePath());
    setWindowTitle(QStringLiteral("%1 - %2 - %3").arg(fileName, dirPath, appLabel));
}

MainToolbar* MainWindow::mainToolbar() const noexcept {
    return m_mainToolbar;
}

QToolButton* MainWindow::toolbarRevealButton() const noexcept {
    return m_toolbarRevealButton;
}

QToolButton* MainWindow::sidebarToggleButton() const noexcept {
    return m_sidebarToggleButton;
}

QSplitter* MainWindow::sidebarSplitter() const noexcept {
    return m_sidebarWidget;
}

QWidget* MainWindow::headingIndexContainer() const noexcept {
    return m_sidebarWidget != nullptr ? m_sidebarWidget->headingIndexContainer() : nullptr;
}

NodeTreeModel* MainWindow::nodeTreeModel() const noexcept {
    return m_sidebarWidget != nullptr ? m_sidebarWidget->nodeTreeModel() : nullptr;
}

QTreeView* MainWindow::sidebarTreeView() const noexcept {
    return m_sidebarWidget != nullptr ? m_sidebarWidget->treeView() : nullptr;
}

NoteEditor* MainWindow::noteEditor() const noexcept {
    return m_noteEditor;
}

SessionController* MainWindow::sessionController() const noexcept {
    return m_sessionController;
}

QAction* MainWindow::openTrashAction() const noexcept {
    return m_mainToolbar != nullptr ? m_mainToolbar->trashAction() : nullptr;
}

TrashDialog* MainWindow::trashDialog() const noexcept {
    return m_trashDialog.data();
}

bool MainWindow::isToolbarPinned() const noexcept {
    return m_toolbarPinned;
}

bool MainWindow::isSidebarVisible() const noexcept {
    return m_sidebarVisible;
}

void MainWindow::setColorPickerCallback(ColorPickerCallback callback) {
    m_colorPickerCallback = std::move(callback);
}

void MainWindow::setMissingDictionaryCallback(MissingDictionaryCallback callback) {
    m_missingDictionaryCallback = std::move(callback);
}

void MainWindow::setSpellMinimizeUnloadDelayMs(int ms) {
    if (m_spellMinimizeUnloadTimer != nullptr) {
        m_spellMinimizeUnloadTimer->setInterval(ms > 0 ? ms : 0);
    }
}

void MainWindow::notifyMissingSpellDictionary() {
    if (m_missingDictionaryCallback) {
        m_missingDictionaryCallback();
        return;
    }

    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QStringLiteral("No Spell-Check Dictionary Found"));
    box.setText(QStringLiteral("No Hunspell dictionary (.aff / .dic) was found on this system."));
#if defined(Q_OS_WIN)
    box.setInformativeText(
        QStringLiteral("How to install dictionaries:\n"
                       "Copy matching Hunspell .aff and .dic files (e.g. en_US.aff / en_US.dic or "
                       "pt_BR.aff / pt_BR.dic) into either folder:\n"
                       "\u2022 <application folder>\\dictionaries\n"
                       "\u2022 %LOCALAPPDATA%\\simple-text-editor\\dictionaries"));
#else
    box.setInformativeText(QStringLiteral(
        "How to install dictionaries:\n"
        "\u2022 Arch Linux / EndeavourOS:\n"
        "    sudo pacman -S hunspell-en_us\n"
        "    (For other languages, install the matching package, e.g. hunspell-pt_br from AUR.)\n\n"
        "Checked paths:\n"
        "\u2022 <application folder>/dictionaries\n"
        "\u2022 ~/.local/share/simple-text-editor/dictionaries\n"
        "\u2022 /usr/share/hunspell\n"
        "\u2022 /usr/share/myspell/dicts\n"
        "\u2022 /usr/share/myspell"));
#endif
    box.setStandardButtons(QMessageBox::Ok);
    box.setTextInteractionFlags(Qt::TextSelectableByMouse);
    box.exec();
}

void MainWindow::setSidebarVisible(bool visible) {
    if (m_sidebarVisible == visible || m_sidebarWidget == nullptr) {
        updateSidebarToggleIcon();
        return;
    }

    if (!visible) {
        if (m_sidebarWidget->width() > 0) {
            m_lastSidebarWidth = m_sidebarWidget->width();
        }
        m_sidebarVisible = false;
        m_sidebarWidget->setVisible(false);
    } else {
        m_sidebarVisible = true;
        m_sidebarWidget->setVisible(true);
        if (m_splitter != nullptr) {
            const int restoreW = std::max(m_sidebarWidget->minimumWidth(), m_lastSidebarWidth);
            const int editorW = std::max(1, m_splitter->width() - restoreW);
            m_splitter->setSizes({restoreW, editorW});
        }
    }
    updateSidebarToggleIcon();
    updateSidebarToggleGeometry();
}

void MainWindow::setToolbarPinned(bool pinned) {
    m_toolbarPinned = pinned;
    if (m_mainToolbar != nullptr) {
        m_mainToolbar->setPinned(pinned);
        m_mainToolbar->setVisible(pinned);
    }
    if (m_toolbarRevealButton != nullptr) {
        m_toolbarRevealButton->setVisible(!pinned);
        if (!pinned) {
            updateRevealButtonGeometry();
            m_toolbarRevealButton->raise();
        }
    }
    updateSidebarToggleGeometry();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event == nullptr) {
        return QMainWindow::eventFilter(watched, event);
    }

    if ((watched == m_splitter || watched == m_sidebarWidget || watched == m_noteEditor) &&
        (event->type() == QEvent::Resize || event->type() == QEvent::Move ||
         event->type() == QEvent::Show || event->type() == QEvent::Hide)) {
        updateSidebarToggleGeometry();
    }

    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event == nullptr || event->type() != QEvent::WindowStateChange ||
        m_sessionController == nullptr) {
        return;
    }

    const auto* stateEvent = static_cast<QWindowStateChangeEvent*>(event);
    const bool isMinimized = windowState().testFlag(Qt::WindowMinimized);
    const bool wasMinimized = stateEvent->oldState().testFlag(Qt::WindowMinimized);

    if (isMinimized) {
        m_sessionController->handleMinimized();
        // Flush Qt's internal widget/icon pixmap cache on minimize without touching note images
        // (NFR-17).
        QPixmapCache::clear();
        if (m_noteEditor != nullptr && m_noteEditor->isSpellCheckEnabled() &&
            m_spellMinimizeUnloadTimer != nullptr) {
            m_spellMinimizeUnloadTimer->start();
        }
    } else {
        if (m_spellMinimizeUnloadTimer != nullptr && m_spellMinimizeUnloadTimer->isActive()) {
            m_spellMinimizeUnloadTimer->stop();
        }
        if (wasMinimized || m_sessionController->isMinimized()) {
            m_sessionController->handleRestored();
        }
        if (wasMinimized && m_noteEditor != nullptr && m_noteEditor->isSpellCheckEnabled()) {
            if (SpellChecker* checker = m_noteEditor->spellChecker();
                checker != nullptr && !checker->isDictionaryLoaded()) {
                checker->reloadDictionaryAsync();
            }
        }
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (m_sessionController != nullptr) {
        m_sessionController->flushNow();
        if (m_sessionController->isSaveInFlight() && m_databaseWorker != nullptr) {
            QEventLoop loop;
            QTimer timeoutTimer;
            timeoutTimer.setSingleShot(true);
            const QMetaObject::Connection savedConn =
                connect(m_sessionController, &SessionController::nodeSaveCompleted, &loop,
                        &QEventLoop::quit);
            const QMetaObject::Connection timerConn =
                connect(&timeoutTimer, &QTimer::timeout, &loop, &QEventLoop::quit);
            timeoutTimer.start(kCloseFlushTimeoutMs);
            if (m_sessionController->isSaveInFlight()) {
                loop.exec(QEventLoop::ExcludeUserInputEvents);
            }
            QObject::disconnect(savedConn);
            QObject::disconnect(timerConn);
        }
    }
    if (m_appConfig != nullptr && m_persistLastDatabasePath) {
        (void)m_appConfig->sync();
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    updateSidebarAutoHide(width());
    updateRevealButtonGeometry();
    updateSidebarToggleGeometry();
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    updateRevealButtonGeometry();
    updateSidebarToggleGeometry();
}

void MainWindow::updateRevealButtonGeometry() {
    if (m_toolbarRevealButton == nullptr) {
        return;
    }
    const int x = width() - m_toolbarRevealButton->width() - kRevealButtonMargin;
    const int y = kRevealButtonMargin;
    m_toolbarRevealButton->move(x > 0 ? x : 0, y);
}

void MainWindow::updateSidebarToggleGeometry() {
    if (m_sidebarToggleButton == nullptr || m_splitter == nullptr) {
        return;
    }

    int x = kSidebarToggleMargin;
    int y = m_splitter->y() + kSidebarToggleMargin;

    if (m_sidebarVisible && m_sidebarWidget != nullptr && m_sidebarWidget->width() > 0) {
        const QPoint sidebarTopRight =
            m_sidebarWidget->mapTo(this, QPoint(m_sidebarWidget->width(), 0));
        x = std::max(0, sidebarTopRight.x() - kSidebarToggleSize - kSidebarToggleMargin);
        y = sidebarTopRight.y() + kSidebarToggleMargin;
    } else if (m_noteEditor != nullptr) {
        const QPoint editorTopLeft = m_noteEditor->mapTo(this, QPoint(0, 0));
        x = editorTopLeft.x() + kSidebarToggleMargin;
        y = editorTopLeft.y() + kSidebarToggleMargin;
    }

    const QRect targetRect(x, y, kSidebarToggleSize, kSidebarToggleSize);
    if (m_sidebarToggleButton->geometry() != targetRect) {
        m_sidebarToggleButton->setGeometry(targetRect);
    }
    m_sidebarToggleButton->raise();
}

void MainWindow::updateSidebarToggleIcon() {
    if (m_sidebarToggleButton == nullptr) {
        return;
    }
    m_sidebarToggleButton->setIcon(makeSidebarToggleIcon(m_sidebarVisible));
    const QString tip =
        m_sidebarVisible ? QStringLiteral("Hide sidebar") : QStringLiteral("Show sidebar");
    m_sidebarToggleButton->setToolTip(tip);
    m_sidebarToggleButton->setAccessibleName(tip);
}

void MainWindow::updateSidebarAutoHide(int windowWidth) {
    if (windowWidth < kSidebarAutoHideWidthPx && m_sidebarVisible) {
        setSidebarVisible(false);
    }
}

QColor MainWindow::pickColor(const QColor& initialColor, const QString& title) {
    if (m_colorPickerCallback) {
        return m_colorPickerCallback(initialColor, title);
    }

    QColorDialog dialog(initialColor.isValid() ? initialColor : QColor(Qt::white), this);
    dialog.setObjectName(QStringLiteral("colorPickerDialog"));
    dialog.setWindowTitle(title);
    dialog.setOption(QColorDialog::ShowAlphaChannel, true);
    dialog.setOption(QColorDialog::DontUseNativeDialog, true);
    dialog.setWindowFlags(Qt::Popup | Qt::FramelessWindowHint);
    dialog.setStyleSheet(QStringLiteral(
        "QColorDialog { background-color: #0D0D0D; color: #FFFFFF; border: 1px solid #333333; }"
        "QLabel { color: #E0E0E0; }"
        "QLineEdit, QSpinBox { background-color: #121212; color: #FFFFFF; "
        "border: 1px solid #333333; padding: 3px 6px; border-radius: 2px; }"
        "QPushButton { background-color: #1A1A1A; color: #FFFFFF; border: 1px solid #333333; "
        "padding: 5px 12px; border-radius: 3px; }"
        "QPushButton:hover { background-color: #2A2A2A; }"
        "QPushButton:pressed { background-color: #333333; }"));

    QWidget* anchor = nullptr;
    if (m_mainToolbar != nullptr) {
        if (title == QStringLiteral("Text Color")) {
            anchor = m_mainToolbar->textColorPickerButton();
        } else if (title == QStringLiteral("Highlight Color")) {
            anchor = m_mainToolbar->highlightColorPickerButton();
        }
    }

    dialog.adjustSize();
    if (anchor != nullptr) {
        QPoint pos = anchor->mapToGlobal(QPoint(0, anchor->height() + 2));
        if (QScreen* screen = anchor->screen(); screen != nullptr) {
            const QRect avail = screen->availableGeometry();
            const QSize dlgSize = dialog.sizeHint();
            if (pos.x() + dlgSize.width() > avail.right()) {
                pos.setX(std::max(avail.left(), avail.right() - dlgSize.width()));
            }
            if (pos.y() + dlgSize.height() > avail.bottom()) {
                pos.setY(std::max(avail.top(),
                                  anchor->mapToGlobal(QPoint(0, 0)).y() - dlgSize.height() - 2));
            }
        }
        dialog.move(pos);
    }

    const bool accepted = (dialog.exec() == QDialog::Accepted);
    activateWindow();
    if (m_noteEditor != nullptr) {
        m_noteEditor->setFocus(Qt::PopupFocusReason);
    }
    return accepted ? dialog.selectedColor() : QColor{};
}

void MainWindow::wireToolbarToEditor() {
    // Section 1: Basic actions.
    connect(m_mainToolbar, &MainToolbar::cutRequested, m_noteEditor, &QTextEdit::cut);
    connect(m_mainToolbar, &MainToolbar::copyRequested, m_noteEditor, &QTextEdit::copy);
    connect(m_mainToolbar, &MainToolbar::pasteRequested, m_noteEditor, &QTextEdit::paste);
    connect(m_mainToolbar, &MainToolbar::undoRequested, m_noteEditor, &QTextEdit::undo);
    connect(m_mainToolbar, &MainToolbar::redoRequested, m_noteEditor, &QTextEdit::redo);

    // Section 2: Typography.
    connect(m_mainToolbar, &MainToolbar::fontCategorySelected, m_noteEditor,
            &NoteEditor::applyFontCategory);
    connect(m_mainToolbar, &MainToolbar::fontPointSizeSelected, m_noteEditor,
            &NoteEditor::applyFontPointSize);
    connect(m_mainToolbar, &MainToolbar::headingLevelSelected, m_noteEditor,
            &NoteEditor::applyHeadingLevel);

    // Section 3: Character style.
    connect(m_mainToolbar, &MainToolbar::boldToggled, m_noteEditor, &NoteEditor::toggleBold);
    connect(m_mainToolbar, &MainToolbar::italicToggled, m_noteEditor, &NoteEditor::toggleItalic);
    connect(m_mainToolbar, &MainToolbar::underlineToggled, m_noteEditor,
            &NoteEditor::toggleUnderline);
    connect(m_mainToolbar, &MainToolbar::textColorApplied, m_noteEditor,
            &NoteEditor::setTextColorValue);
    connect(m_mainToolbar, &MainToolbar::highlightColorApplied, m_noteEditor,
            &NoteEditor::setHighlightColorValue);
    connect(m_mainToolbar, &MainToolbar::textColorPickerRequested, this, [this]() {
        const QColor chosen =
            pickColor(m_mainToolbar->lastTextColor(), QStringLiteral("Text Color"));
        if (chosen.isValid()) {
            m_mainToolbar->setLastTextColor(chosen);
            m_noteEditor->setTextColorValue(chosen);
        }
    });
    connect(m_mainToolbar, &MainToolbar::highlightColorPickerRequested, this, [this]() {
        const QColor chosen =
            pickColor(m_mainToolbar->lastHighlightColor(), QStringLiteral("Highlight Color"));
        if (chosen.isValid()) {
            m_mainToolbar->setLastHighlightColor(chosen);
            m_noteEditor->setHighlightColorValue(chosen);
        }
    });
    connect(m_mainToolbar, &MainToolbar::toggleCaseRequested, m_noteEditor,
            &NoteEditor::toggleSelectionCase);

    // Section 4: Paragraph.
    connect(m_mainToolbar, &MainToolbar::alignmentSelected, m_noteEditor,
            &NoteEditor::setParagraphAlignment);
    connect(m_mainToolbar, &MainToolbar::decreaseIndentRequested, m_noteEditor,
            &NoteEditor::decreaseIndent);
    connect(m_mainToolbar, &MainToolbar::increaseIndentRequested, m_noteEditor,
            &NoteEditor::increaseIndent);

    // Section 5: Lists.
    connect(m_mainToolbar, &MainToolbar::listStyleSelected, m_noteEditor,
            &NoteEditor::setListStyle);
    connect(m_mainToolbar, &MainToolbar::listToggleRequested, m_noteEditor,
            &NoteEditor::toggleListStyle);

    // Special character insertion (FR-16).
    connect(m_mainToolbar, &MainToolbar::specialCharacterSelected, this, [this](const QString& ch) {
        if (m_noteEditor == nullptr || ch.isEmpty()) {
            return;
        }
        m_noteEditor->setFocus();
        m_noteEditor->insertPlainText(ch);
    });

    // Section 6: Text zoom.
    connect(m_mainToolbar, &MainToolbar::zoomOutRequested, m_noteEditor, &NoteEditor::zoomOutStep);
    connect(m_mainToolbar, &MainToolbar::zoomResetRequested, m_noteEditor, &NoteEditor::resetZoom);
    connect(m_mainToolbar, &MainToolbar::zoomInRequested, m_noteEditor, &NoteEditor::zoomInStep);

    // FR-19: Lightweight on-demand spell check toggle (disabled by default on startup, NFR-20).
    connect(m_mainToolbar, &MainToolbar::spellCheckToggled, this, [this](bool enabled) {
        if (m_noteEditor == nullptr) {
            return;
        }
        m_noteEditor->setSpellCheckEnabled(enabled);
        if (!enabled) {
            return;
        }
        const auto* checker = m_noteEditor->spellChecker();
        if (checker == nullptr || !checker->hasConfiguredDictionary()) {
            m_noteEditor->setSpellCheckEnabled(false);
            if (m_mainToolbar != nullptr) {
                m_mainToolbar->setSpellCheckChecked(false);
            }
            notifyMissingSpellDictionary();
        }
    });

    // Editor -> Toolbar sync.
    connect(m_noteEditor, &NoteEditor::zoomPercentChanged, m_mainToolbar,
            &MainToolbar::setZoomPercent);
    connect(m_noteEditor, &NoteEditor::formatStateChanged, m_mainToolbar,
            &MainToolbar::syncFormatState);

    // FR-20: Integrated toolbar search & shortcuts.
    connect(m_mainToolbar, &MainToolbar::searchQueryChanged, this,
            &MainWindow::handleSearchQueryChanged);
    connect(m_mainToolbar, &MainToolbar::searchNextRequested, this,
            &MainWindow::handleSearchNextRequested);
    connect(m_mainToolbar, &MainToolbar::searchPreviousRequested, this,
            &MainWindow::handleSearchPreviousRequested);
    connect(m_mainToolbar, &MainToolbar::searchJumpToMatchRequested, this,
            &MainWindow::handleSearchJumpToMatch);
    connect(m_mainToolbar, &MainToolbar::searchCleared, this, &MainWindow::handleSearchCleared);
    connect(m_noteEditor, &NoteEditor::searchMatchFocusChanged, this,
            &MainWindow::handleEditorSearchMatchFocusChanged);

    auto activateSearch = [this]() {
        if (!m_toolbarPinned) {
            setToolbarPinned(true);
        }
        if (m_mainToolbar != nullptr) {
            m_mainToolbar->focusSearchInput();
        }
    };

    m_findShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_F), this);
    connect(m_findShortcut, &QShortcut::activated, this, activateSearch);

    m_findF3Shortcut = new QShortcut(QKeySequence(Qt::Key_F3), this);
    connect(m_findF3Shortcut, &QShortcut::activated, this, activateSearch);

    m_findPrevShortcut = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F3), this);
    connect(m_findPrevShortcut, &QShortcut::activated, this,
            &MainWindow::handleSearchPreviousRequested);
}

} // namespace ste
