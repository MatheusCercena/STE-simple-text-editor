#include "ui/MainToolbar.h"
#include "ui/SpecialCharPicker.h"
#include "utils/FontRegistry.h"

#include <QAction>
#include <QColor>
#include <QComboBox>
#include <QFont>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QShortcut>
#include <QSignalBlocker>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QWidgetAction>

#include <array>
#include <cstddef>

namespace ste {

namespace {

constexpr int kFontComboWidth = 112;
constexpr int kFontSizeComboWidth = 48;
constexpr int kHeadingComboWidth = 68;
constexpr int kZoomReadoutWidth = 42;
constexpr int kSearchInputWidth = 148;
constexpr int kSearchScopeButtonWidth = 42;
constexpr int kSearchNavButtonWidth = 22;
constexpr int kSearchCountMinWidth = 38;

constexpr std::array<int, 15> kFontSizePresets = {
    8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 72,
};

} // namespace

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
    m_listButton->setFixedSize(42, kCompactButtonSize);
    connect(m_listButton, &QToolButton::clicked, this,
            [this]() { emit listToggleRequested(m_lastListStyle); });
    addWidget(m_listButton);
}

void MainToolbar::buildSpecialCharSection() {
    m_specialCharMenu = new QMenu(this);
    m_specialCharMenu->setObjectName(QStringLiteral("specialCharMenu"));
    m_specialCharMenu->setPalette(palette());

    m_specialCharPicker = new SpecialCharPicker(m_specialCharMenu);
    auto* pickerAction = new QWidgetAction(m_specialCharMenu);
    pickerAction->setDefaultWidget(m_specialCharPicker);
    m_specialCharMenu->addAction(pickerAction);

    connect(m_specialCharPicker, &SpecialCharPicker::characterSelected, this,
            [this](const QString& ch) {
                if (m_specialCharMenu != nullptr) {
                    m_specialCharMenu->close();
                }
                emit specialCharacterSelected(ch);
            });

    m_specialCharButton =
        makeIconButton(this, QStringLiteral("specialCharButton"), makeSpecialCharIcon(),
                       QStringLiteral("Insert special character"));
    m_specialCharButton->setPopupMode(QToolButton::InstantPopup);
    m_specialCharButton->setMenu(m_specialCharMenu);
    addWidget(m_specialCharButton);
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

    addSeparator();
    buildSearchSection();
}

void MainToolbar::buildSearchSection() {
    m_searchDebounceTimer = new QTimer(this);
    m_searchDebounceTimer->setSingleShot(true);
    m_searchDebounceTimer->setInterval(kSearchDebounceMs);
    connect(m_searchDebounceTimer, &QTimer::timeout, this, [this]() {
        if (m_searchLineEdit == nullptr) {
            return;
        }
        const QString query = m_searchLineEdit->text();
        if (!query.isEmpty()) {
            emit searchQueryChanged(query, m_searchScope);
        }
    });

    m_searchLineEdit = new QLineEdit(this);
    m_searchLineEdit->setObjectName(QStringLiteral("searchLineEdit"));
    m_searchLineEdit->setPlaceholderText(QStringLiteral("Search..."));
    m_searchLineEdit->setToolTip(QStringLiteral("Search (Ctrl+F)"));
    m_searchLineEdit->setAccessibleName(QStringLiteral("Search"));
    m_searchLineEdit->setClearButtonEnabled(true);
    m_searchLineEdit->setFixedWidth(kSearchInputWidth);
    m_searchLineEdit->setFixedHeight(kCompactButtonSize);
    m_searchLineEdit->setStyleSheet(QStringLiteral("QLineEdit#searchLineEdit {"
                                                   "  background-color: #0D0D0D;"
                                                   "  color: #FFFFFF;"
                                                   "  border: 1px solid #2A2A2A;"
                                                   "  border-radius: 3px;"
                                                   "  padding: 0 4px;"
                                                   "  selection-background-color: #2A2A2A;"
                                                   "}"
                                                   "QLineEdit#searchLineEdit:focus {"
                                                   "  border-color: #555555;"
                                                   "}"));

    connect(m_searchLineEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (text.isEmpty()) {
            m_searchDebounceTimer->stop();
            setSearchNavigationVisible(false);
            if (m_searchCountLabel != nullptr) {
                m_searchCountLabel->clear();
            }
            emit searchCleared();
            return;
        }
        setSearchNavigationVisible(true);
        m_searchDebounceTimer->start();
    });

    connect(m_searchLineEdit, &QLineEdit::returnPressed, this, [this]() {
        if (m_searchLineEdit == nullptr) {
            return;
        }
        const QString query = m_searchLineEdit->text();
        if (query.isEmpty()) {
            return;
        }
        if (m_searchDebounceTimer != nullptr && m_searchDebounceTimer->isActive()) {
            m_searchDebounceTimer->stop();
            emit searchQueryChanged(query, m_searchScope);
        } else {
            emit searchNextRequested();
        }
    });

    auto* escapeShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), m_searchLineEdit, nullptr,
                                         nullptr, Qt::WidgetShortcut);
    connect(escapeShortcut, &QShortcut::activated, this, &MainToolbar::clearSearch);

    addWidget(m_searchLineEdit);

    m_searchScopeButton =
        makeTextButton(this, QStringLiteral("searchScopeButton"), QStringLiteral("Node"), QString{},
                       true, kSearchScopeButtonWidth);
    updateSearchScopeButtonVisuals();
    connect(m_searchScopeButton, &QToolButton::toggled, this, [this](bool checked) {
        const SearchScope nextScope = checked ? SearchScope::AllNodes : SearchScope::CurrentNode;
        if (m_searchScope == nextScope) {
            return;
        }
        m_searchScope = nextScope;
        updateSearchScopeButtonVisuals();
        if (m_searchLineEdit != nullptr && !m_searchLineEdit->text().isEmpty()) {
            if (m_searchDebounceTimer != nullptr) {
                m_searchDebounceTimer->stop();
            }
            emit searchQueryChanged(m_searchLineEdit->text(), m_searchScope);
        }
    });
    addWidget(m_searchScopeButton);

    m_searchPrevButton =
        makeTextButton(this, QStringLiteral("searchPrevButton"), QStringLiteral("\u25B2"),
                       QStringLiteral("Previous match (Shift+F3)"), false, kSearchNavButtonWidth);
    connect(m_searchPrevButton, &QToolButton::clicked, this, &MainToolbar::searchPreviousRequested);
    m_searchPrevAction = addWidget(m_searchPrevButton);

    m_searchNextButton =
        makeTextButton(this, QStringLiteral("searchNextButton"), QStringLiteral("\u25BC"),
                       QStringLiteral("Next match (F3)"), false, kSearchNavButtonWidth);
    connect(m_searchNextButton, &QToolButton::clicked, this, &MainToolbar::searchNextRequested);
    m_searchNextAction = addWidget(m_searchNextButton);

    m_searchCountLabel = new QLabel(this);
    m_searchCountLabel->setObjectName(QStringLiteral("searchCountLabel"));
    m_searchCountLabel->setAlignment(Qt::AlignCenter);
    m_searchCountLabel->setMinimumWidth(kSearchCountMinWidth);
    m_searchCountLabel->setFixedHeight(kCompactButtonSize);
    m_searchCountLabel->setStyleSheet(QStringLiteral("QLabel#searchCountLabel {"
                                                     "  color: #AAAAAA;"
                                                     "  padding: 0 4px;"
                                                     "}"));
    m_searchCountAction = addWidget(m_searchCountLabel);

    setSearchNavigationVisible(false);
}

QString MainToolbar::searchQuery() const {
    return m_searchLineEdit != nullptr ? m_searchLineEdit->text() : QString{};
}

bool MainToolbar::isSearchNavigationVisible() const noexcept {
    return m_searchPrevAction != nullptr && m_searchPrevAction->isVisible() &&
           m_searchNextAction != nullptr && m_searchNextAction->isVisible() &&
           m_searchCountAction != nullptr && m_searchCountAction->isVisible();
}

void MainToolbar::setSearchScope(SearchScope scope) {
    if (m_searchScope == scope) {
        return;
    }
    m_searchScope = scope;
    if (m_searchScopeButton != nullptr) {
        const QSignalBlocker blocker(m_searchScopeButton);
        m_searchScopeButton->setChecked(scope == SearchScope::AllNodes);
    }
    updateSearchScopeButtonVisuals();
    if (m_searchLineEdit != nullptr && !m_searchLineEdit->text().isEmpty()) {
        if (m_searchDebounceTimer != nullptr) {
            m_searchDebounceTimer->stop();
        }
        emit searchQueryChanged(m_searchLineEdit->text(), m_searchScope);
    }
}

void MainToolbar::focusSearchInput() {
    if (m_searchLineEdit == nullptr) {
        return;
    }
    m_searchLineEdit->setFocus(Qt::ShortcutFocusReason);
    m_searchLineEdit->selectAll();
}

void MainToolbar::clearSearch() {
    if (m_searchDebounceTimer != nullptr) {
        m_searchDebounceTimer->stop();
    }
    setSearchNavigationVisible(false);
    if (m_searchCountLabel != nullptr) {
        m_searchCountLabel->clear();
    }
    if (m_searchLineEdit != nullptr && !m_searchLineEdit->text().isEmpty()) {
        const QSignalBlocker blocker(m_searchLineEdit);
        m_searchLineEdit->clear();
    }
    emit searchCleared();
}

void MainToolbar::setSearchMatchStatus(int currentIndex, int totalCount) {
    if (m_searchCountLabel == nullptr) {
        return;
    }
    const int safeTotal = totalCount > 0 ? totalCount : 0;
    const int displayCurrent =
        (safeTotal > 0 && currentIndex >= 0 && currentIndex < safeTotal) ? (currentIndex + 1) : 0;
    m_searchCountLabel->setText(QStringLiteral("%1 / %2").arg(displayCurrent).arg(safeTotal));
    const bool hasMatches = safeTotal > 0;
    if (m_searchPrevButton != nullptr) {
        m_searchPrevButton->setEnabled(hasMatches);
    }
    if (m_searchNextButton != nullptr) {
        m_searchNextButton->setEnabled(hasMatches);
    }
}

void MainToolbar::updateSearchScopeButtonVisuals() {
    if (m_searchScopeButton == nullptr) {
        return;
    }
    if (m_searchScope == SearchScope::AllNodes) {
        m_searchScopeButton->setText(QStringLiteral("All"));
        m_searchScopeButton->setToolTip(
            QStringLiteral("Scope: All nodes (click to search current node)"));
        m_searchScopeButton->setAccessibleName(QStringLiteral("Search scope: All nodes"));
    } else {
        m_searchScopeButton->setText(QStringLiteral("Node"));
        m_searchScopeButton->setToolTip(
            QStringLiteral("Scope: Current node (click to search all nodes)"));
        m_searchScopeButton->setAccessibleName(QStringLiteral("Search scope: Current node"));
    }
}

void MainToolbar::setSearchNavigationVisible(bool visible) {
    if (m_searchPrevAction != nullptr) {
        m_searchPrevAction->setVisible(visible);
    }
    if (m_searchNextAction != nullptr) {
        m_searchNextAction->setVisible(visible);
    }
    if (m_searchCountAction != nullptr) {
        m_searchCountAction->setVisible(visible);
    }
}

} // namespace ste
