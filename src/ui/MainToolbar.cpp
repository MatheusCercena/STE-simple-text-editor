#include "ui/MainToolbar.h"

#include <QAction>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QFont>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPalette>
#include <QRect>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSize>
#include <QSizePolicy>
#include <QString>
#include <QToolButton>
#include <QWidget>
#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ste {

namespace {

constexpr int kToolbarBorderBottom = 1;
constexpr int kToolbarPadH = 2; // Half of previous 4px horizontal padding.
constexpr int kToolbarPadV = 1; // Half of previous 2px vertical padding.
constexpr int kToolbarSpacing = 2;
constexpr int kSeparatorSlotWidth = 7;
constexpr int kSeparatorVisualHeight = MainToolbar::kCompactButtonSize - 8;
constexpr int kDefaultSearchInputWidth = 148;
constexpr int kBaseFontPx = 12;
constexpr int kBaseStatusFontPx = 10;
constexpr int kPickerArrowBaseWidth = 14;
constexpr int kPickerArrowIconBaseW = 10;
constexpr int kPickerArrowIconBaseH = 16;
constexpr int kListMenuButtonBaseWidth = 14;

struct UpdatesGuard {
    QWidget* widget = nullptr;
    bool wasEnabled = false;
    explicit UpdatesGuard(QWidget* w) : widget(w), wasEnabled(w != nullptr && w->updatesEnabled()) {
        if (wasEnabled) {
            widget->setUpdatesEnabled(false);
        }
    }
    ~UpdatesGuard() {
        if (wasEnabled && widget != nullptr) {
            widget->setUpdatesEnabled(true);
        }
    }
};

void setWidgetFontPixelSize(QWidget* widget, int pixelSize) {
    if (widget == nullptr) {
        return;
    }
    QFont f = widget->font();
    if (f.pixelSize() != pixelSize) {
        f.setPixelSize(pixelSize);
        widget->setFont(f);
    }
}

int scaleDim(int baseValue, double scale, int minValue = 1) {
    return std::max(minValue,
                    static_cast<int>(std::lround(static_cast<double>(baseValue) * scale)));
}

int scaledRowCenterY(int rowIndex, int rowHeight, int padV, int itemHeight) {
    const int rowTop = rowIndex * rowHeight;
    const int rowUsableHeight = std::max(1, rowHeight - kToolbarBorderBottom);
    const int innerHeight = std::max(0, rowUsableHeight - (2 * padV));
    return rowTop + padV + std::max(0, (innerHeight - itemHeight) / 2);
}

} // namespace

MainToolbar::MainToolbar(QWidget* parent) : QToolBar(QStringLiteral("Main Toolbar"), parent) {
    setObjectName(QStringLiteral("mainToolbar"));
    setMovable(false);
    setFloatable(false);
    setAllowedAreas(Qt::TopToolBarArea);
    setContextMenuPolicy(Qt::PreventContextMenu);
    setContentsMargins(0, 0, 0, 0);
    setIconSize(QSize(kIconLogicalSize, kIconLogicalSize));
    setFixedHeight(kToolbarRowHeight);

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
                       "  spacing: 0px;"
                       "  padding: 0px;"
                       "}"
                       "QWidget#toolbarContentHost {"
                       "  background-color: #000000;"
                       "}"
                       "QFrame#toolbarSeparatorLine {"
                       "  background-color: #1F1F1F;"
                       "  border: none;"
                       "}"
                       "QToolBar#mainToolbar QToolButton {"
                       "  background-color: #000000;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid transparent;"
                       "  border-radius: 3px;"
                       "  padding: 1px;"
                       "  font-size: 12px;"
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
                       "QToolBar#mainToolbar QToolButton#textColorPickerButton,"
                       "QToolBar#mainToolbar QToolButton#highlightColorPickerButton {"
                       "  border-left: 1px solid #2A2A2A;"
                       "  border-top-left-radius: 0px;"
                       "  border-bottom-left-radius: 0px;"
                       "  padding: 1px 0px;"
                       "}"
                       "QToolBar#mainToolbar QToolButton#textColorButton,"
                       "QToolBar#mainToolbar QToolButton#highlightColorButton {"
                       "  border-top-right-radius: 0px;"
                       "  border-bottom-right-radius: 0px;"
                       "}"
                       "QToolBar#mainToolbar QToolButton#hamburgerButton::menu-indicator,"
                       "QToolBar#mainToolbar QToolButton#specialCharButton::menu-indicator {"
                       "  image: none;"
                       "  width: 0px;"
                       "}"
                       "QToolBar#mainToolbar QToolButton#listButton {"
                       "  padding: 1px 15px 1px 2px;"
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
                       "  padding: 0px 3px;"
                       "  font-size: 12px;"
                       "  min-height: 0px;"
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

    // Single host widget prevents QToolBarLayout from hiding overflowing controls into a '>>'
    // menu so we can wrap cleanly into two rows and keep keyboard-activated controls reachable.
    m_contentHost = new QWidget(this);
    m_contentHost->setObjectName(QStringLiteral("toolbarContentHost"));
    m_contentHost->setMinimumWidth(0);
    m_contentHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    addWidget(m_contentHost);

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

    m_hamburgerButton = makeIconButton(m_contentHost, QStringLiteral("hamburgerButton"),
                                       makeHamburgerIcon(), QStringLiteral("Menu"));
    m_hamburgerButton->setPopupMode(QToolButton::InstantPopup);
    m_hamburgerButton->setMenu(m_hamburgerMenu);
    addLayoutItem(m_hamburgerButton);

    addLayoutSeparator();
    buildBasicSection();
    addLayoutSeparator();
    buildTypographySection();
    addLayoutSeparator();
    buildCharacterStyleSection();
    addLayoutSeparator();
    buildParagraphSection();
    addLayoutSeparator();
    buildListSection();
    addLayoutSeparator();
    buildSpecialCharSection();
    addLayoutSeparator();
    buildZoomSection();

    // Discreet save status indicator (FR-07), pinned left of the pin button on row 1.
    m_saveStatusLabel = new QLabel(m_contentHost);
    m_saveStatusLabel->setObjectName(QStringLiteral("saveStatusLabel"));
    m_saveStatusLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_saveStatusLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    m_saveStatusLabel->setAccessibleName(QStringLiteral("Save status"));
    setSaveStatus(SessionController::SaveState::Clean);

    // Pin/unpin toggle button (FR-05), always anchored at top-right corner of row 1.
    m_pinButton = makeIconButton(m_contentHost, QStringLiteral("pinButton"), makePinIcon(),
                                 QStringLiteral("Pin toolbar"), true);
    m_pinButton->setChecked(true);
    updatePinButtonVisuals(true);
    connect(m_pinButton, &QToolButton::toggled, this, [this](bool pinned) {
        updatePinButtonVisuals(pinned);
        emit pinToggled(pinned);
    });

    relayoutItems();
}

void MainToolbar::addLayoutItem(QWidget* widget, bool isSeparator, bool isSearchGroup) {
    if (widget == nullptr) {
        return;
    }
    if (widget->parentWidget() != m_contentHost) {
        widget->setParent(m_contentHost);
    }
    int naturalW = kSeparatorSlotWidth;
    if (!isSeparator) {
        naturalW = widget->width() > 0 ? widget->width() : widget->sizeHint().width();
    }
    m_layoutItems.push_back(ToolbarItem{
        .widget = widget,
        .naturalWidth = naturalW,
        .isSeparator = isSeparator,
        .isSearchGroup = isSearchGroup,
    });
}

int MainToolbar::minimumUsableWidth() const {
    int naturalSum = 0;
    int itemCount = 0;
    for (const ToolbarItem& item : m_layoutItems) {
        if (item.widget == nullptr) {
            continue;
        }
        int w = item.naturalWidth;
        if (item.isSearchGroup && m_searchLineEdit != nullptr) {
            const int scopeW = m_searchScopeButton != nullptr ? 46 : 0;
            w = kDefaultSearchInputWidth + (scopeW > 0 ? kToolbarSpacing + scopeW : 0);
        }
        if (itemCount > 0) {
            naturalSum += kToolbarSpacing;
        }
        naturalSum += w;
        ++itemCount;
    }
    // Reserve space for the save status badge ("Saved 00:00:00") and pin button, then compute
    // minimum usable width based on the 2-row toolbar layout (half of the 1-row width).
    constexpr int kReserveSaveStatusWidth = 88;
    const int fullNaturalWidth = naturalSum + kToolbarSpacing + kReserveSaveStatusWidth +
                                 kToolbarSpacing + kCompactButtonSize + (2 * kToolbarPadH);
    const int twoRowNaturalWidth =
        static_cast<int>(std::ceil(static_cast<double>(fullNaturalWidth) / 2.0));
    return static_cast<int>(std::ceil(static_cast<double>(twoRowNaturalWidth) * kMinToolbarScale));
}

void MainToolbar::addLayoutSeparator() {
    auto* sep = new QWidget(m_contentHost);
    sep->setObjectName(QStringLiteral("toolbarSeparator"));
    sep->setFixedSize(kSeparatorSlotWidth, kCompactButtonSize);
    auto* line = new QFrame(sep);
    line->setObjectName(QStringLiteral("toolbarSeparatorLine"));
    line->setGeometry((kSeparatorSlotWidth - 1) / 2,
                      (kCompactButtonSize - kSeparatorVisualHeight) / 2, 1, kSeparatorVisualHeight);
    addLayoutItem(sep, true, false);
}

void MainToolbar::resizeEvent(QResizeEvent* event) {
    QToolBar::resizeEvent(event);
    relayoutItems();
}

void MainToolbar::showEvent(QShowEvent* event) {
    QToolBar::showEvent(event);
    relayoutItems();
}

void MainToolbar::relayoutItems() {
    if (m_relayoutInProgress || m_contentHost == nullptr || m_pinButton == nullptr) {
        return;
    }
    const int totalWidth = width();
    if (totalWidth <= 0) {
        return;
    }

    const QScopedValueRollback<bool> relayoutGuard(m_relayoutInProgress, true);
    const UpdatesGuard updatesGuard(this);

    const int n = static_cast<int>(m_layoutItems.size());

    // Natural search child widths (independent of current scale).
    const QList<QWidget*> searchChildren = {
        static_cast<QWidget*>(m_searchLineEdit),       static_cast<QWidget*>(m_searchScopeButton),
        static_cast<QWidget*>(m_searchPrevButton),     static_cast<QWidget*>(m_searchNextButton),
        static_cast<QWidget*>(m_searchCountContainer),
    };
    const int searchChildNaturalWidths[5] = {
        kDefaultSearchInputWidth, 46, 26, 26, 68,
    };

    int naturalSearchWidth = 0;
    int visibleSearchChildren = 0;
    for (int ci = 0; ci < searchChildren.size(); ++ci) {
        QWidget* child = searchChildren.at(ci);
        if (child == nullptr || child->isHidden()) {
            continue;
        }
        if (visibleSearchChildren > 0) {
            naturalSearchWidth += kToolbarSpacing;
        }
        naturalSearchWidth += searchChildNaturalWidths[ci];
        ++visibleSearchChildren;
    }

    const bool showSaveStatus =
        m_saveStatusLabel != nullptr && !m_saveStatusLabel->text().isEmpty();
    int saveNaturalWidth = 0;
    if (showSaveStatus) {
        QFont baseStatusFont = m_saveStatusLabel->font();
        baseStatusFont.setPixelSize(kBaseStatusFontPx);
        saveNaturalWidth = std::max(
            44, QFontMetrics(baseStatusFont).horizontalAdvance(m_saveStatusLabel->text()) + 12);
    }

    auto naturalItemWidth = [&](int index) {
        const ToolbarItem& item = m_layoutItems[static_cast<std::size_t>(index)];
        if (item.widget == nullptr) {
            return 0;
        }
        return item.isSearchGroup ? naturalSearchWidth : item.naturalWidth;
    };

    auto sumNaturalRange = [&](int startIdx, int endIdxExclusive) {
        int sum = 0;
        int count = 0;
        for (int i = startIdx; i < endIdxExclusive; ++i) {
            if (m_layoutItems[static_cast<std::size_t>(i)].widget == nullptr) {
                continue;
            }
            if (count > 0) {
                sum += kToolbarSpacing;
            }
            sum += naturalItemWidth(i);
            ++count;
        }
        return sum;
    };

    auto trimRowSplit = [&](int rawSplit) {
        int row1End = rawSplit;
        while (row1End > 0 && m_layoutItems[static_cast<std::size_t>(row1End - 1)].isSeparator) {
            --row1End;
        }
        int row2Start = row1End;
        while (row2Start < n && m_layoutItems[static_cast<std::size_t>(row2Start)].isSeparator) {
            ++row2Start;
        }
        return std::pair<int, int>{row1End, row2Start};
    };

    const int rightNaturalWidth =
        kCompactButtonSize + (showSaveStatus ? saveNaturalWidth + kToolbarSpacing : 0);
    const int fullRow1NaturalWidth =
        sumNaturalRange(0, n) + kToolbarSpacing + rightNaturalWidth + (2 * kToolbarPadH);

    // Three-regime layout:
    // 1) Everything fits on 1 row at full scale (scale = 1.0, height = 36px).
    // 2) Overflows 1 row -> wrap to 2 rows at FULL scale (scale = 1.0, height = 72px),
    //    Row 1 left-aligned, Row 2 right-aligned in natural left-to-right order.
    // 3) Even 2 rows at full scale don't fit -> balanced 2-row split scaled proportionally so
    //    no buttons ever disappear.
    int row1End = n;
    int row2Start = n;
    double scale = 1.0;

    if (fullRow1NaturalWidth <= totalWidth) {
        // Regime 1: Single row at full scale.
        m_rowCount = 1;
        row1End = n;
        row2Start = n;
        scale = 1.0;
    } else {
        m_rowCount = 2;
        const int availRow1AtFull =
            std::max(0, totalWidth - (2 * kToolbarPadH) - rightNaturalWidth - kToolbarSpacing);

        // Try greedy 2-row wrap at full scale first.
        int greedySplit = 0;
        int usedRow1 = 0;
        for (int i = 0; i < n; ++i) {
            const int w = naturalItemWidth(i);
            const int nextUsed = (i == 0 ? 0 : usedRow1 + kToolbarSpacing) + w;
            if (nextUsed <= availRow1AtFull) {
                usedRow1 = nextUsed;
                greedySplit = i + 1;
            } else {
                break;
            }
        }
        const auto [greedyRow1End, greedyRow2Start] = trimRowSplit(greedySplit);
        const int greedyRow2Width = sumNaturalRange(greedyRow2Start, n) + (2 * kToolbarPadH);

        if (greedyRow2Start < n && greedyRow2Width <= totalWidth) {
            // Regime 2: Two rows fit cleanly at full 100% scale.
            row1End = greedyRow1End;
            row2Start = greedyRow2Start;
            scale = 1.0;
        } else {
            // Regime 3: Even 2 rows overflow at full scale -> pick the split minimizing the
            // wider row so proportional scaling keeps buttons as large as possible.
            int bestRow1End = greedyRow1End;
            int bestRow2Start = greedyRow2Start;
            int bestMaxRowWidth = fullRow1NaturalWidth;

            for (int candidate = 1; candidate < n; ++candidate) {
                const auto [c1End, c2Start] = trimRowSplit(candidate);
                const int r1W = sumNaturalRange(0, c1End) + kToolbarSpacing + rightNaturalWidth +
                                (2 * kToolbarPadH);
                const int r2W = sumNaturalRange(c2Start, n) + (2 * kToolbarPadH);
                const int worstW = std::max(r1W, r2W);
                if (worstW < bestMaxRowWidth) {
                    bestMaxRowWidth = worstW;
                    bestRow1End = c1End;
                    bestRow2Start = c2Start;
                }
            }

            row1End = bestRow1End;
            row2Start = bestRow2Start;
            const double rawScale = (bestMaxRowWidth > 0) ? static_cast<double>(totalWidth) /
                                                                static_cast<double>(bestMaxRowWidth)
                                                          : 1.0;
            scale = std::clamp(rawScale, 0.1, 1.0);
        }
    }

    m_currentScale = scale;

    const int scaledRowHeight = scaleDim(kToolbarRowHeight, scale, 12);
    const int targetHeight = (m_rowCount == 2) ? (scaledRowHeight * 2) : scaledRowHeight;
    const int scaledBtnH = scaleDim(kCompactButtonSize, scale, 8);
    const int scaledIconPx = scaleDim(kIconLogicalSize, scale, 8);
    const int scaledPadH = scaleDim(kToolbarPadH, scale, 1);
    const int scaledPadV = scaleDim(kToolbarPadV, scale, 0);
    const int scaledGap = scaleDim(kToolbarSpacing, scale, 1);
    const int scaledFontPx = scaleDim(kBaseFontPx, scale, 7);
    const int scaledStatusFontPx = scaleDim(kBaseStatusFontPx, scale, 6);
    const int scaledSepLineH = scaleDim(kSeparatorVisualHeight, scale, 6);
    const int scaledListMenuW = scaleDim(kListMenuButtonBaseWidth, scale, 7);

    if (minimumHeight() != targetHeight || maximumHeight() != targetHeight ||
        height() != targetHeight) {
        setFixedHeight(targetHeight);
    }
    const QRect hostRect(0, 0, totalWidth, targetHeight);
    if (m_contentHost->geometry() != hostRect) {
        m_contentHost->setGeometry(hostRect);
    }

    // Update font pixel size only when it changed (avoids needless repaint churn).
    if (scaledFontPx != m_lastAppliedFontPx) {
        m_lastAppliedFontPx = scaledFontPx;
        setWidgetFontPixelSize(m_fontComboBox, scaledFontPx);
        setWidgetFontPixelSize(m_fontSizeComboBox, scaledFontPx);
        setWidgetFontPixelSize(m_headingComboBox, scaledFontPx);
        setWidgetFontPixelSize(m_toggleCaseButton, scaledFontPx);
        setWidgetFontPixelSize(m_zoomResetButton, scaledFontPx);
        setWidgetFontPixelSize(m_searchLineEdit, scaledFontPx);
        setWidgetFontPixelSize(m_searchScopeButton, scaledFontPx);
        setWidgetFontPixelSize(m_searchPrevButton, std::max(6, scaledFontPx - 1));
        setWidgetFontPixelSize(m_searchNextButton, std::max(6, scaledFontPx - 1));
        setWidgetFontPixelSize(m_searchIndexEdit, scaledFontPx);
        setWidgetFontPixelSize(m_searchTotalLabel, scaledFontPx);
    }
    if (scaledStatusFontPx != m_lastAppliedStatusFontPx && m_saveStatusLabel != nullptr) {
        m_lastAppliedStatusFontPx = scaledStatusFontPx;
        setWidgetFontPixelSize(m_saveStatusLabel, scaledStatusFontPx);
    }
    if (scaledListMenuW != m_lastAppliedListMenuWidth && m_listButton != nullptr) {
        m_lastAppliedListMenuWidth = scaledListMenuW;
        m_listButton->setStyleSheet(QStringLiteral("QToolButton#listButton {"
                                                   "  padding: 1px %1px 1px 1px;"
                                                   "}"
                                                   "QToolButton#listButton::menu-button {"
                                                   "  border: none;"
                                                   "  border-left: 1px solid #2A2A2A;"
                                                   "  width: %2px;"
                                                   "  subcontrol-origin: border;"
                                                   "  subcontrol-position: top right;"
                                                   "}")
                                        .arg(scaledListMenuW + 1)
                                        .arg(scaledListMenuW));
    }

    // Scale icon sizes on all icon buttons.
    const QSize iconSize(scaledIconPx, scaledIconPx);
    const QSize arrowIconSize(scaleDim(kPickerArrowIconBaseW, scale, 4),
                              scaleDim(kPickerArrowIconBaseH, scale, 6));
    auto applyIconSize = [](QToolButton* btn, const QSize& sz) {
        if (btn != nullptr && btn->iconSize() != sz) {
            btn->setIconSize(sz);
        }
    };
    applyIconSize(m_hamburgerButton, iconSize);
    applyIconSize(m_pinButton, iconSize);
    applyIconSize(m_cutButton, iconSize);
    applyIconSize(m_copyButton, iconSize);
    applyIconSize(m_pasteButton, iconSize);
    applyIconSize(m_undoButton, iconSize);
    applyIconSize(m_redoButton, iconSize);
    applyIconSize(m_boldButton, iconSize);
    applyIconSize(m_italicButton, iconSize);
    applyIconSize(m_underlineButton, iconSize);
    applyIconSize(m_textColorButton, iconSize);
    applyIconSize(m_textColorPickerButton, arrowIconSize);
    applyIconSize(m_highlightColorButton, iconSize);
    applyIconSize(m_highlightColorPickerButton, arrowIconSize);
    applyIconSize(m_alignLeftButton, iconSize);
    applyIconSize(m_alignCenterButton, iconSize);
    applyIconSize(m_alignRightButton, iconSize);
    applyIconSize(m_alignJustifyButton, iconSize);
    applyIconSize(m_decreaseIndentButton, iconSize);
    applyIconSize(m_increaseIndentButton, iconSize);
    applyIconSize(m_listButton, iconSize);
    applyIconSize(m_specialCharButton, iconSize);
    applyIconSize(m_zoomOutButton, iconSize);
    applyIconSize(m_zoomInButton, iconSize);

    // Compute scaled widths for every item.
    std::vector<int> itemWidths(static_cast<std::size_t>(n), 0);
    for (int i = 0; i < n; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        const ToolbarItem& item = m_layoutItems[idx];
        if (item.widget == nullptr) {
            continue;
        }
        if (item.isSeparator) {
            itemWidths[idx] = scaleDim(kSeparatorSlotWidth, scale, 3);
        } else if (item.isSearchGroup) {
            itemWidths[idx] = scaleDim(naturalSearchWidth, scale, 16);
        } else {
            itemWidths[idx] = scaleDim(item.naturalWidth, scale, 8);
        }
    }

    const int pinWidth = scaleDim(kCompactButtonSize, scale, 12);
    const int saveWidth = showSaveStatus ? scaleDim(saveNaturalWidth, scale, 20) : 0;
    const int rightClusterWidth = pinWidth + (showSaveStatus ? saveWidth + scaledGap : 0);

    auto absorbRoundingOverflow = [&](int startIdx, int endIdxExclusive, int availWidth) {
        int totalW = 0;
        int count = 0;
        for (int i = startIdx; i < endIdxExclusive; ++i) {
            if (m_layoutItems[static_cast<std::size_t>(i)].widget == nullptr) {
                continue;
            }
            if (count > 0) {
                totalW += scaledGap;
            }
            totalW += itemWidths[static_cast<std::size_t>(i)];
            ++count;
        }
        int overflow = totalW - availWidth;
        if (overflow <= 0) {
            return;
        }
        for (int i = startIdx; i < endIdxExclusive && overflow > 0; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            if (m_layoutItems[idx].isSearchGroup) {
                const int shave = std::min(overflow, std::max(0, itemWidths[idx] - 40));
                itemWidths[idx] -= shave;
                overflow -= shave;
            }
        }
        for (int i = startIdx; i < endIdxExclusive && overflow > 0; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            if (m_layoutItems[idx].widget == m_fontComboBox) {
                const int shave = std::min(overflow, std::max(0, itemWidths[idx] - 40));
                itemWidths[idx] -= shave;
                overflow -= shave;
            }
        }
    };

    const int availRow1Left =
        std::max(0, totalWidth - (2 * scaledPadH) - rightClusterWidth - scaledGap);
    const int availRow2 = std::max(0, totalWidth - (2 * scaledPadH));
    absorbRoundingOverflow(0, row1End, availRow1Left);
    if (m_rowCount == 2) {
        absorbRoundingOverflow(row2Start, n, availRow2);
    }

    // Helper to apply geometry and internal child sizes diff-only.
    auto placeItem = [&](int index, int xPos, int rowIndex) {
        const auto idx = static_cast<std::size_t>(index);
        const ToolbarItem& item = m_layoutItems[idx];
        QWidget* widget = item.widget;
        if (widget == nullptr) {
            return;
        }
        const int w = itemWidths[idx];
        const int yPos = scaledRowCenterY(rowIndex, scaledRowHeight, scaledPadV, scaledBtnH);
        const QRect rect(xPos, yPos, w, scaledBtnH);
        if (widget->geometry() != rect) {
            widget->setGeometry(rect);
        }
        if (widget->isHidden()) {
            widget->setVisible(true);
        }

        if (item.isSeparator) {
            if (auto* line = widget->findChild<QFrame*>(QStringLiteral("toolbarSeparatorLine"))) {
                const QRect lineRect((w - 1) / 2, (scaledBtnH - scaledSepLineH) / 2, 1,
                                     scaledSepLineH);
                if (line->geometry() != lineRect) {
                    line->setGeometry(lineRect);
                }
            }
        } else if (widget == m_textColorContainer) {
            const int pickerW = std::min(w - 4, scaleDim(kPickerArrowBaseWidth, scale, 6));
            const int mainW = std::max(4, w - pickerW);
            if (m_textColorButton != nullptr) {
                m_textColorButton->setFixedSize(mainW, scaledBtnH);
            }
            if (m_textColorPickerButton != nullptr) {
                m_textColorPickerButton->setFixedSize(pickerW, scaledBtnH);
            }
        } else if (widget == m_highlightColorContainer) {
            const int pickerW = std::min(w - 4, scaleDim(kPickerArrowBaseWidth, scale, 6));
            const int mainW = std::max(4, w - pickerW);
            if (m_highlightColorButton != nullptr) {
                m_highlightColorButton->setFixedSize(mainW, scaledBtnH);
            }
            if (m_highlightColorPickerButton != nullptr) {
                m_highlightColorPickerButton->setFixedSize(pickerW, scaledBtnH);
            }
        } else if (item.isSearchGroup && m_searchLineEdit != nullptr) {
            int otherW = 0;
            for (int ci = 1; ci < searchChildren.size(); ++ci) {
                QWidget* child = searchChildren.at(ci);
                if (child == nullptr || child->isHidden()) {
                    continue;
                }
                const int cw = scaleDim(searchChildNaturalWidths[ci], scale, 10);
                if (ci == 4) {
                    const int idxW = scaleDim(34, scale, 14);
                    const int totW = std::max(10, cw - idxW - 4);
                    if (m_searchIndexEdit != nullptr) {
                        m_searchIndexEdit->setFixedSize(idxW, std::max(8, scaledBtnH - 4));
                    }
                    if (m_searchTotalLabel != nullptr) {
                        m_searchTotalLabel->setFixedSize(totW, scaledBtnH);
                    }
                }
                child->setFixedSize(cw, scaledBtnH);
                otherW += cw + scaledGap;
            }
            const int inputW = std::max(28, w - otherW);
            if (m_searchLineEdit->minimumWidth() != inputW ||
                m_searchLineEdit->maximumWidth() != inputW ||
                m_searchLineEdit->height() != scaledBtnH) {
                m_searchLineEdit->setFixedSize(inputW, scaledBtnH);
            }
            if (widget->minimumWidth() != w || widget->maximumWidth() != w ||
                widget->height() != scaledBtnH) {
                widget->setFixedSize(w, scaledBtnH);
            }
        } else if (widget->minimumWidth() != w || widget->maximumWidth() != w ||
                   widget->height() != scaledBtnH) {
            widget->setFixedSize(w, scaledBtnH);
        }
    };

    // Hide only trimmed separators sitting between row1End and row2Start.
    for (int i = row1End; i < row2Start; ++i) {
        QWidget* widget = m_layoutItems[static_cast<std::size_t>(i)].widget;
        if (widget != nullptr && !widget->isHidden()) {
            widget->setVisible(false);
        }
    }

    // Row 1: left-aligned items.
    int x = scaledPadH;
    for (int i = 0; i < row1End; ++i) {
        placeItem(i, x, 0);
        x += itemWidths[static_cast<std::size_t>(i)] + scaledGap;
    }

    // Row 2: right-aligned items in natural left-to-right order.
    if (m_rowCount == 2) {
        int xRight = totalWidth - scaledPadH;
        for (int i = n - 1; i >= row2Start; --i) {
            const int w = itemWidths[static_cast<std::size_t>(i)];
            const int leftEdge = std::max(scaledPadH, xRight - w);
            placeItem(i, leftEdge, 1);
            xRight = leftEdge - scaledGap;
        }
    }

    // Row 1 right edge: Save status (when non-empty) + Pin button.
    const int row1Y = scaledRowCenterY(0, scaledRowHeight, scaledPadV, scaledBtnH);
    const int pinX = std::max(scaledPadH, totalWidth - scaledPadH - pinWidth);
    const QRect pinRect(pinX, row1Y, pinWidth, scaledBtnH);
    if (m_pinButton->minimumWidth() != pinWidth || m_pinButton->maximumWidth() != pinWidth ||
        m_pinButton->height() != scaledBtnH) {
        m_pinButton->setFixedSize(pinWidth, scaledBtnH);
    }
    if (m_pinButton->geometry() != pinRect) {
        m_pinButton->setGeometry(pinRect);
    }
    if (m_pinButton->isHidden()) {
        m_pinButton->setVisible(true);
    }
    if (m_saveStatusLabel != nullptr) {
        if (showSaveStatus) {
            const int statusX = std::max(scaledPadH, pinX - scaledGap - saveWidth);
            const QRect statusRect(statusX, row1Y, saveWidth, scaledBtnH);
            if (m_saveStatusLabel->geometry() != statusRect) {
                m_saveStatusLabel->setGeometry(statusRect);
            }
            if (m_saveStatusLabel->isHidden()) {
                m_saveStatusLabel->setVisible(true);
            }
        } else if (!m_saveStatusLabel->isHidden()) {
            m_saveStatusLabel->setVisible(false);
        }
    }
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

void MainToolbar::setLastTextColor(const QColor& color) {
    if (!color.isValid()) {
        return;
    }
    m_lastTextColor = color;
    updateColorButtonIcons(m_lastTextColor, m_lastHighlightColor);
}

void MainToolbar::setLastHighlightColor(const QColor& color) {
    m_lastHighlightColor = color;
    updateColorButtonIcons(m_lastTextColor, m_lastHighlightColor);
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

    const bool hadText = !m_saveStatusLabel->text().isEmpty();
    const int prevWidth = hadText ? m_saveStatusLabel->sizeHint().width() : 0;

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
    const bool hasText = !text.isEmpty();
    const int nextWidth = hasText ? m_saveStatusLabel->sizeHint().width() : 0;
    if (hasText != hadText || (hasText && nextWidth != prevWidth)) {
        relayoutItems();
    }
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
