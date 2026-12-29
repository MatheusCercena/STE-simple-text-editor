#include "ui/MainToolbar.h"

#include "utils/FontRegistry.h"

#include <QAbstractItemView>
#include <QAction>
#include <QColor>
#include <QComboBox>
#include <QFont>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPixmap>
#include <QPointF>
#include <QRectF>
#include <QSignalBlocker>
#include <QSize>
#include <QSizePolicy>
#include <QString>
#include <QToolButton>
#include <QWidget>

#include <array>

namespace ste {

namespace {

constexpr int kToolbarHeight = 36;
constexpr int kIconLogicalSize = 16;
constexpr int kCompactButtonSize = 24;
constexpr int kFontComboWidth = 112;
constexpr int kFontSizeComboWidth = 48;
constexpr int kHeadingComboWidth = 68;
constexpr int kZoomReadoutWidth = 42;

constexpr std::array<int, 15> kFontSizePresets = {
    8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 72,
};

QPen whitePen(qreal width = 1.4) {
    QPen pen(QColor(Qt::white));
    pen.setWidthF(width);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    return pen;
}

QIcon makeHamburgerIcon() {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setPen(whitePen(1.6));
    p.drawLine(QPointF(2.5, 4.0), QPointF(13.5, 4.0));
    p.drawLine(QPointF(2.5, 8.0), QPointF(13.5, 8.0));
    p.drawLine(QPointF(2.5, 12.0), QPointF(13.5, 12.0));
    return QIcon(pixmap);
}

QIcon makePinIcon() {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(whitePen(1.4));
    p.drawLine(QPointF(5.0, 3.0), QPointF(11.0, 3.0));
    p.drawLine(QPointF(6.2, 3.0), QPointF(5.5, 8.5));
    p.drawLine(QPointF(9.8, 3.0), QPointF(10.5, 8.5));
    p.drawLine(QPointF(3.5, 8.5), QPointF(12.5, 8.5));
    p.drawLine(QPointF(8.0, 8.5), QPointF(8.0, 13.5));
    return QIcon(pixmap);
}

QIcon makeCutIcon() {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(whitePen(1.3));
    p.drawEllipse(QPointF(4.5, 11.5), 2.0, 2.0);
    p.drawEllipse(QPointF(11.5, 11.5), 2.0, 2.0);
    p.drawLine(QPointF(5.8, 9.8), QPointF(12.0, 3.0));
    p.drawLine(QPointF(10.2, 9.8), QPointF(4.0, 3.0));
    return QIcon(pixmap);
}

QIcon makeCopyIcon() {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setPen(whitePen(1.3));
    p.drawRect(QRectF(5.5, 4.5, 7.0, 8.5));
    p.drawLine(QPointF(3.5, 2.5), QPointF(10.0, 2.5));
    p.drawLine(QPointF(3.5, 2.5), QPointF(3.5, 10.5));
    return QIcon(pixmap);
}

QIcon makePasteIcon() {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setPen(whitePen(1.3));
    p.drawRect(QRectF(3.5, 4.0, 9.0, 9.5));
    p.drawRect(QRectF(6.0, 2.2, 4.0, 2.5));
    p.drawLine(QPointF(5.5, 8.0), QPointF(10.5, 8.0));
    p.drawLine(QPointF(5.5, 10.5), QPointF(9.0, 10.5));
    return QIcon(pixmap);
}

QIcon makeUndoIcon() {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(whitePen(1.4));
    p.drawLine(QPointF(3.5, 6.5), QPointF(9.5, 6.5));
    p.drawLine(QPointF(3.5, 6.5), QPointF(6.0, 4.0));
    p.drawLine(QPointF(3.5, 6.5), QPointF(6.0, 9.0));
    p.drawArc(QRectF(6.5, 6.5, 6.0, 5.5), 90 * 16, -180 * 16);
    p.drawLine(QPointF(6.5, 12.0), QPointF(9.5, 12.0));
    return QIcon(pixmap);
}

QIcon makeRedoIcon() {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(whitePen(1.4));
    p.drawLine(QPointF(12.5, 6.5), QPointF(6.5, 6.5));
    p.drawLine(QPointF(12.5, 6.5), QPointF(10.0, 4.0));
    p.drawLine(QPointF(12.5, 6.5), QPointF(10.0, 9.0));
    p.drawArc(QRectF(3.5, 6.5, 6.0, 5.5), 90 * 16, 180 * 16);
    p.drawLine(QPointF(6.5, 12.0), QPointF(9.5, 12.0));
    return QIcon(pixmap);
}

QIcon makeAlignIcon(Qt::Alignment alignment) {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setPen(whitePen(1.4));

    const std::array<qreal, 4> ys = {3.5, 6.5, 9.5, 12.5};
    const std::array<qreal, 4> widths = {
        11.0,
        (alignment == Qt::AlignJustify) ? 11.0 : 7.5,
        11.0,
        (alignment == Qt::AlignJustify) ? 11.0 : 6.0,
    };

    for (std::size_t i = 0; i < ys.size(); ++i) {
        qreal x1 = 2.5;
        if (alignment == Qt::AlignHCenter) {
            x1 = (kIconLogicalSize - widths[i]) / 2.0;
        } else if (alignment == Qt::AlignRight) {
            x1 = kIconLogicalSize - 2.5 - widths[i];
        }
        p.drawLine(QPointF(x1, ys[i]), QPointF(x1 + widths[i], ys[i]));
    }
    return QIcon(pixmap);
}

QIcon makeIndentIcon(bool increase) {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(whitePen(1.3));
    p.drawLine(QPointF(2.5, 3.5), QPointF(13.5, 3.5));
    p.drawLine(QPointF(7.0, 6.5), QPointF(13.5, 6.5));
    p.drawLine(QPointF(7.0, 9.5), QPointF(13.5, 9.5));
    p.drawLine(QPointF(2.5, 12.5), QPointF(13.5, 12.5));
    if (increase) {
        p.drawLine(QPointF(2.5, 6.0), QPointF(4.8, 8.0));
        p.drawLine(QPointF(4.8, 8.0), QPointF(2.5, 10.0));
    } else {
        p.drawLine(QPointF(4.8, 6.0), QPointF(2.5, 8.0));
        p.drawLine(QPointF(2.5, 8.0), QPointF(4.8, 10.0));
    }
    return QIcon(pixmap);
}

QIcon makeListIcon() {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(whitePen(1.4));
    p.setBrush(QColor(Qt::white));
    for (const qreal y : {4.0, 8.0, 12.0}) {
        p.drawEllipse(QPointF(3.2, y), 1.0, 1.0);
        p.drawLine(QPointF(6.5, y), QPointF(13.5, y));
    }
    return QIcon(pixmap);
}

QIcon makeTextColorIcon(const QColor& color) {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    QFont font = p.font();
    font.setBold(true);
    font.setPixelSize(11);
    p.setFont(font);
    p.setPen(QColor(Qt::white));
    p.drawText(QRectF(0, 0, kIconLogicalSize, 12), Qt::AlignCenter, QStringLiteral("A"));
    const QColor barColor = color.isValid() ? color : QColor(Qt::white);
    p.fillRect(QRectF(2.5, 12.5, 11.0, 2.5), barColor);
    return QIcon(pixmap);
}

QIcon makeHighlightColorIcon(const QColor& color) {
    QPixmap pixmap(kIconLogicalSize, kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(whitePen(1.2));
    p.drawLine(QPointF(9.5, 2.5), QPointF(12.5, 5.5));
    p.drawLine(QPointF(9.5, 2.5), QPointF(4.5, 7.5));
    p.drawLine(QPointF(12.5, 5.5), QPointF(7.5, 10.5));
    p.drawLine(QPointF(4.5, 7.5), QPointF(7.5, 10.5));
    p.drawLine(QPointF(4.5, 7.5), QPointF(3.5, 11.0));
    p.drawLine(QPointF(7.5, 10.5), QPointF(3.5, 11.0));
    if (color.isValid() && color != Qt::transparent) {
        p.fillRect(QRectF(2.5, 12.5, 11.0, 2.5), color);
    } else {
        p.setPen(QPen(QColor(0x66, 0x66, 0x66), 1.0));
        p.drawRect(QRectF(2.5, 12.5, 11.0, 2.2));
    }
    return QIcon(pixmap);
}

QToolButton* makeIconButton(QWidget* parent, const QString& objectName, const QIcon& icon,
                            const QString& tooltip, bool checkable = false) {
    auto* button = new QToolButton(parent);
    button->setObjectName(objectName);
    button->setIcon(icon);
    button->setToolTip(tooltip);
    button->setAccessibleName(tooltip);
    button->setCheckable(checkable);
    button->setAutoRaise(true);
    button->setFixedSize(kCompactButtonSize, kCompactButtonSize);
    return button;
}

QToolButton* makeTextButton(QWidget* parent, const QString& objectName, const QString& text,
                            const QString& tooltip, bool checkable = false, int width = 24) {
    auto* button = new QToolButton(parent);
    button->setObjectName(objectName);
    button->setText(text);
    button->setToolTip(tooltip);
    button->setAccessibleName(tooltip);
    button->setCheckable(checkable);
    button->setAutoRaise(true);
    button->setFixedSize(width, kCompactButtonSize);
    return button;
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
                       "QToolBar#mainToolbar QToolButton#hamburgerButton::menu-indicator {"
                       "  image: none;"
                       "  width: 0px;"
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

void MainToolbar::buildBasicSection() {
    m_cutButton =
        makeIconButton(this, QStringLiteral("cutButton"), makeCutIcon(), QStringLiteral("Cut"));
    connect(m_cutButton, &QToolButton::clicked, this, &MainToolbar::cutRequested);
    addWidget(m_cutButton);

    m_copyButton =
        makeIconButton(this, QStringLiteral("copyButton"), makeCopyIcon(), QStringLiteral("Copy"));
    connect(m_copyButton, &QToolButton::clicked, this, &MainToolbar::copyRequested);
    addWidget(m_copyButton);

    m_pasteButton = makeIconButton(this, QStringLiteral("pasteButton"), makePasteIcon(),
                                   QStringLiteral("Paste"));
    connect(m_pasteButton, &QToolButton::clicked, this, &MainToolbar::pasteRequested);
    addWidget(m_pasteButton);

    m_undoButton = makeIconButton(this, QStringLiteral("undoButton"), makeUndoIcon(),
                                  QStringLiteral("Undo (Ctrl+Z)"));
    connect(m_undoButton, &QToolButton::clicked, this, &MainToolbar::undoRequested);
    addWidget(m_undoButton);

    m_redoButton = makeIconButton(this, QStringLiteral("redoButton"), makeRedoIcon(),
                                  QStringLiteral("Redo (Ctrl+Y)"));
    connect(m_redoButton, &QToolButton::clicked, this, &MainToolbar::redoRequested);
    addWidget(m_redoButton);
}

void MainToolbar::buildTypographySection() {
    // Strictly the 3 curated Noto categories (ADR 0006, FR-14).
    m_fontComboBox = new QComboBox(this);
    m_fontComboBox->setObjectName(QStringLiteral("fontComboBox"));
    m_fontComboBox->setToolTip(QStringLiteral("Font family"));
    m_fontComboBox->setAccessibleName(QStringLiteral("Font family"));
    m_fontComboBox->setFixedWidth(kFontComboWidth);
    m_fontComboBox->setFixedHeight(kCompactButtonSize);
    m_fontComboBox->setFocusPolicy(Qt::NoFocus);
    const auto& specs = FontRegistry::curatedFonts();
    const QStringList names = FontRegistry::primaryFamilyNames();
    for (int i = 0; i < names.size() && i < static_cast<int>(specs.size()); ++i) {
        m_fontComboBox->addItem(names.at(i),
                                static_cast<int>(specs[static_cast<std::size_t>(i)].category));
    }
    connect(m_fontComboBox, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index < 0) {
            return;
        }
        const auto category = static_cast<FontCategory>(m_fontComboBox->itemData(index).toInt());
        emit fontCategorySelected(category);
    });
    addWidget(m_fontComboBox);

    m_fontSizeComboBox = new QComboBox(this);
    m_fontSizeComboBox->setObjectName(QStringLiteral("fontSizeComboBox"));
    m_fontSizeComboBox->setToolTip(QStringLiteral("Font size"));
    m_fontSizeComboBox->setAccessibleName(QStringLiteral("Font size"));
    m_fontSizeComboBox->setFixedWidth(kFontSizeComboWidth);
    m_fontSizeComboBox->setFixedHeight(kCompactButtonSize);
    m_fontSizeComboBox->setFocusPolicy(Qt::NoFocus);
    for (const int size : kFontSizePresets) {
        m_fontSizeComboBox->addItem(QString::number(size), size);
    }
    if (const int defaultIdx = m_fontSizeComboBox->findData(kDefaultFontPointSize);
        defaultIdx >= 0) {
        m_fontSizeComboBox->setCurrentIndex(defaultIdx);
    }
    connect(m_fontSizeComboBox, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index < 0) {
            return;
        }
        emit fontPointSizeSelected(m_fontSizeComboBox->itemData(index).toInt());
    });
    addWidget(m_fontSizeComboBox);

    m_headingComboBox = new QComboBox(this);
    m_headingComboBox->setObjectName(QStringLiteral("headingComboBox"));
    m_headingComboBox->setToolTip(QStringLiteral("Heading style"));
    m_headingComboBox->setAccessibleName(QStringLiteral("Heading style"));
    m_headingComboBox->setFixedWidth(kHeadingComboWidth);
    m_headingComboBox->setFixedHeight(kCompactButtonSize);
    m_headingComboBox->setFocusPolicy(Qt::NoFocus);
    m_headingComboBox->addItem(QStringLiteral("Normal"), 0);
    m_headingComboBox->addItem(QStringLiteral("H1"), 1);
    m_headingComboBox->addItem(QStringLiteral("H2"), 2);
    m_headingComboBox->addItem(QStringLiteral("H3"), 3);
    connect(m_headingComboBox, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index < 0) {
            return;
        }
        emit headingLevelSelected(m_headingComboBox->itemData(index).toInt());
    });
    addWidget(m_headingComboBox);
}

void MainToolbar::buildCharacterStyleSection() {
    m_boldButton = makeTextButton(this, QStringLiteral("boldButton"), QStringLiteral("B"),
                                  QStringLiteral("Bold"), true);
    QFont boldFont = m_boldButton->font();
    boldFont.setBold(true);
    m_boldButton->setFont(boldFont);
    connect(m_boldButton, &QToolButton::clicked, this, &MainToolbar::boldToggled);
    addWidget(m_boldButton);

    m_italicButton = makeTextButton(this, QStringLiteral("italicButton"), QStringLiteral("I"),
                                    QStringLiteral("Italic"), true);
    QFont italicFont = m_italicButton->font();
    italicFont.setItalic(true);
    m_italicButton->setFont(italicFont);
    connect(m_italicButton, &QToolButton::clicked, this, &MainToolbar::italicToggled);
    addWidget(m_italicButton);

    m_underlineButton = makeTextButton(this, QStringLiteral("underlineButton"), QStringLiteral("U"),
                                       QStringLiteral("Underline"), true);
    QFont underlineFont = m_underlineButton->font();
    underlineFont.setUnderline(true);
    m_underlineButton->setFont(underlineFont);
    connect(m_underlineButton, &QToolButton::clicked, this, &MainToolbar::underlineToggled);
    addWidget(m_underlineButton);

    m_textColorButton = makeIconButton(this, QStringLiteral("textColorButton"),
                                       makeTextColorIcon(Qt::white), QStringLiteral("Text color"));
    connect(m_textColorButton, &QToolButton::clicked, this, &MainToolbar::textColorPickerRequested);
    addWidget(m_textColorButton);

    m_highlightColorButton =
        makeIconButton(this, QStringLiteral("highlightColorButton"),
                       makeHighlightColorIcon(QColor()), QStringLiteral("Highlight color"));
    connect(m_highlightColorButton, &QToolButton::clicked, this,
            &MainToolbar::highlightColorPickerRequested);
    addWidget(m_highlightColorButton);

    m_toggleCaseButton =
        makeTextButton(this, QStringLiteral("toggleCaseButton"), QStringLiteral("Aa"),
                       QStringLiteral("Toggle case"), false, 26);
    connect(m_toggleCaseButton, &QToolButton::clicked, this, &MainToolbar::toggleCaseRequested);
    addWidget(m_toggleCaseButton);
}

void MainToolbar::buildParagraphSection() {
    m_alignLeftButton =
        makeIconButton(this, QStringLiteral("alignLeftButton"), makeAlignIcon(Qt::AlignLeft),
                       QStringLiteral("Align left"), true);
    connect(m_alignLeftButton, &QToolButton::clicked, this,
            [this]() { emit alignmentSelected(Qt::AlignLeft); });
    addWidget(m_alignLeftButton);

    m_alignCenterButton =
        makeIconButton(this, QStringLiteral("alignCenterButton"), makeAlignIcon(Qt::AlignHCenter),
                       QStringLiteral("Align center"), true);
    connect(m_alignCenterButton, &QToolButton::clicked, this,
            [this]() { emit alignmentSelected(Qt::AlignHCenter); });
    addWidget(m_alignCenterButton);

    m_alignRightButton =
        makeIconButton(this, QStringLiteral("alignRightButton"), makeAlignIcon(Qt::AlignRight),
                       QStringLiteral("Align right"), true);
    connect(m_alignRightButton, &QToolButton::clicked, this,
            [this]() { emit alignmentSelected(Qt::AlignRight); });
    addWidget(m_alignRightButton);

    m_alignJustifyButton =
        makeIconButton(this, QStringLiteral("alignJustifyButton"), makeAlignIcon(Qt::AlignJustify),
                       QStringLiteral("Justify"), true);
    connect(m_alignJustifyButton, &QToolButton::clicked, this,
            [this]() { emit alignmentSelected(Qt::AlignJustify); });
    addWidget(m_alignJustifyButton);

    m_decreaseIndentButton =
        makeIconButton(this, QStringLiteral("decreaseIndentButton"), makeIndentIcon(false),
                       QStringLiteral("Decrease indent"));
    connect(m_decreaseIndentButton, &QToolButton::clicked, this,
            &MainToolbar::decreaseIndentRequested);
    addWidget(m_decreaseIndentButton);

    m_increaseIndentButton =
        makeIconButton(this, QStringLiteral("increaseIndentButton"), makeIndentIcon(true),
                       QStringLiteral("Increase indent"));
    connect(m_increaseIndentButton, &QToolButton::clicked, this,
            &MainToolbar::increaseIndentRequested);
    addWidget(m_increaseIndentButton);
}

void MainToolbar::buildListSection() {
    m_listMenu = new QMenu(this);
    m_listMenu->setObjectName(QStringLiteral("listMenu"));

    m_bulletListAction = m_listMenu->addAction(QStringLiteral("Bullet list (\u2022)"));
    m_bulletListAction->setObjectName(QStringLiteral("bulletListAction"));
    m_bulletListAction->setCheckable(true);
    connect(m_bulletListAction, &QAction::triggered, this, [this]() {
        m_lastListStyle = EditorListStyle::Bullet;
        emit listStyleSelected(EditorListStyle::Bullet);
    });

    m_arrowListAction = m_listMenu->addAction(QStringLiteral("Arrow list (\u2192)"));
    m_arrowListAction->setObjectName(QStringLiteral("arrowListAction"));
    m_arrowListAction->setCheckable(true);
    connect(m_arrowListAction, &QAction::triggered, this, [this]() {
        m_lastListStyle = EditorListStyle::Arrow;
        emit listStyleSelected(EditorListStyle::Arrow);
    });

    m_numberedListAction = m_listMenu->addAction(QStringLiteral("Numbered list (1.)"));
    m_numberedListAction->setObjectName(QStringLiteral("numberedListAction"));
    m_numberedListAction->setCheckable(true);
    connect(m_numberedListAction, &QAction::triggered, this, [this]() {
        m_lastListStyle = EditorListStyle::Numbered;
        emit listStyleSelected(EditorListStyle::Numbered);
    });

    m_listMenu->addSeparator();

    m_removeListAction = m_listMenu->addAction(QStringLiteral("None"));
    m_removeListAction->setObjectName(QStringLiteral("removeListAction"));
    connect(m_removeListAction, &QAction::triggered, this,
            [this]() { emit listStyleSelected(EditorListStyle::None); });

    m_listButton = new QToolButton(this);
    m_listButton->setObjectName(QStringLiteral("listButton"));
    m_listButton->setIcon(makeListIcon());
    m_listButton->setToolTip(QStringLiteral("List style"));
    m_listButton->setAccessibleName(QStringLiteral("List style"));
    m_listButton->setCheckable(true);
    m_listButton->setAutoRaise(true);
    m_listButton->setPopupMode(QToolButton::MenuButtonPopup);
    m_listButton->setMenu(m_listMenu);
    m_listButton->setFixedSize(36, kCompactButtonSize);
    connect(m_listButton, &QToolButton::clicked, this,
            [this]() { emit listToggleRequested(m_lastListStyle); });
    addWidget(m_listButton);
}

void MainToolbar::buildZoomSection() {
    m_zoomOutButton = makeTextButton(this, QStringLiteral("zoomOutButton"), QStringLiteral("-"),
                                     QStringLiteral("Zoom out"), false, 22);
    connect(m_zoomOutButton, &QToolButton::clicked, this, &MainToolbar::zoomOutRequested);
    addWidget(m_zoomOutButton);

    m_zoomResetButton =
        makeTextButton(this, QStringLiteral("zoomResetButton"), QStringLiteral("100%"),
                       QStringLiteral("Reset zoom (100%)"), false, kZoomReadoutWidth);
    connect(m_zoomResetButton, &QToolButton::clicked, this, &MainToolbar::zoomResetRequested);
    addWidget(m_zoomResetButton);

    m_zoomInButton = makeTextButton(this, QStringLiteral("zoomInButton"), QStringLiteral("+"),
                                    QStringLiteral("Zoom in"), false, 22);
    connect(m_zoomInButton, &QToolButton::clicked, this, &MainToolbar::zoomInRequested);
    addWidget(m_zoomInButton);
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

QToolButton* MainToolbar::cutButton() const noexcept {
    return m_cutButton;
}

QToolButton* MainToolbar::copyButton() const noexcept {
    return m_copyButton;
}

QToolButton* MainToolbar::pasteButton() const noexcept {
    return m_pasteButton;
}

QToolButton* MainToolbar::undoButton() const noexcept {
    return m_undoButton;
}

QToolButton* MainToolbar::redoButton() const noexcept {
    return m_redoButton;
}

QComboBox* MainToolbar::fontComboBox() const noexcept {
    return m_fontComboBox;
}

QComboBox* MainToolbar::fontSizeComboBox() const noexcept {
    return m_fontSizeComboBox;
}

QComboBox* MainToolbar::headingComboBox() const noexcept {
    return m_headingComboBox;
}

QToolButton* MainToolbar::boldButton() const noexcept {
    return m_boldButton;
}

QToolButton* MainToolbar::italicButton() const noexcept {
    return m_italicButton;
}

QToolButton* MainToolbar::underlineButton() const noexcept {
    return m_underlineButton;
}

QToolButton* MainToolbar::textColorButton() const noexcept {
    return m_textColorButton;
}

QToolButton* MainToolbar::highlightColorButton() const noexcept {
    return m_highlightColorButton;
}

QToolButton* MainToolbar::toggleCaseButton() const noexcept {
    return m_toggleCaseButton;
}

QToolButton* MainToolbar::alignLeftButton() const noexcept {
    return m_alignLeftButton;
}

QToolButton* MainToolbar::alignCenterButton() const noexcept {
    return m_alignCenterButton;
}

QToolButton* MainToolbar::alignRightButton() const noexcept {
    return m_alignRightButton;
}

QToolButton* MainToolbar::alignJustifyButton() const noexcept {
    return m_alignJustifyButton;
}

QToolButton* MainToolbar::decreaseIndentButton() const noexcept {
    return m_decreaseIndentButton;
}

QToolButton* MainToolbar::increaseIndentButton() const noexcept {
    return m_increaseIndentButton;
}

QToolButton* MainToolbar::listButton() const noexcept {
    return m_listButton;
}

QMenu* MainToolbar::listMenu() const noexcept {
    return m_listMenu;
}

QAction* MainToolbar::bulletListAction() const noexcept {
    return m_bulletListAction;
}

QAction* MainToolbar::arrowListAction() const noexcept {
    return m_arrowListAction;
}

QAction* MainToolbar::numberedListAction() const noexcept {
    return m_numberedListAction;
}

QAction* MainToolbar::removeListAction() const noexcept {
    return m_removeListAction;
}

QToolButton* MainToolbar::zoomOutButton() const noexcept {
    return m_zoomOutButton;
}

QToolButton* MainToolbar::zoomResetButton() const noexcept {
    return m_zoomResetButton;
}

QToolButton* MainToolbar::zoomInButton() const noexcept {
    return m_zoomInButton;
}

QLabel* MainToolbar::saveStatusLabel() const noexcept {
    return m_saveStatusLabel;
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
