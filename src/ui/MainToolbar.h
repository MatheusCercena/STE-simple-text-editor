#pragma once

#include "app/SessionController.h"
#include "ui/NoteEditor.h"

#include <QColor>
#include <QDateTime>
#include <QString>
#include <QToolBar>
#include <Qt>

#include <vector>

class QAction;
class QComboBox;
class QEvent;
class QIcon;
class QIntValidator;
class QLabel;
class QLineEdit;
class QMenu;
class QResizeEvent;
class QShowEvent;
class QTimer;
class QToolButton;
class QWidget;

namespace ste {

class SpecialCharPicker;

enum class SearchScope {
    CurrentNode,
    AllNodes,
};

class MainToolbar : public QToolBar {
    Q_OBJECT

public:
    static constexpr int kSearchDebounceMs = 175;
    static constexpr int kToolbarRowHeight = 36;
    static constexpr int kIconLogicalSize = 24;
    static constexpr int kCompactButtonSize = 30;
    // Market-standard compact desktop minimum clickable target (18px button, ~14px icon).
    static constexpr int kMinCompactButtonSize = 18;
    static constexpr double kMinToolbarScale =
        static_cast<double>(kMinCompactButtonSize) / static_cast<double>(kCompactButtonSize);

    explicit MainToolbar(QWidget* parent = nullptr);
    ~MainToolbar() override;

    int rowCount() const noexcept { return m_rowCount; }
    double currentScale() const noexcept { return m_currentScale; }
    int minimumUsableWidth() const;

    // Navigation / global controls (FR-02, FR-05).
    QToolButton* hamburgerButton() const noexcept { return m_hamburgerButton; }
    QMenu* hamburgerMenu() const noexcept { return m_hamburgerMenu; }
    QToolButton* pinButton() const noexcept { return m_pinButton; }

    QAction* newFileAction() const noexcept { return m_newFileAction; }
    QAction* openFileAction() const noexcept { return m_openFileAction; }
    QAction* saveFileAction() const noexcept { return m_saveFileAction; }
    QAction* saveAsAction() const noexcept { return m_saveAsAction; }
    QAction* exportPdfAction() const noexcept { return m_exportPdfAction; }
    QAction* exportDatabaseAction() const noexcept { return m_exportDatabaseAction; }
    QAction* trashAction() const noexcept { return m_trashAction; }
    QAction* settingsAction() const noexcept { return m_settingsAction; }

    // FR-13 Section 1: Basic actions.
    QToolButton* cutButton() const noexcept { return m_cutButton; }
    QToolButton* copyButton() const noexcept { return m_copyButton; }
    QToolButton* pasteButton() const noexcept { return m_pasteButton; }
    QToolButton* undoButton() const noexcept { return m_undoButton; }
    QToolButton* redoButton() const noexcept { return m_redoButton; }

    // FR-13 Section 2: Typography.
    QComboBox* fontComboBox() const noexcept { return m_fontComboBox; }
    QComboBox* fontSizeComboBox() const noexcept { return m_fontSizeComboBox; }
    QComboBox* headingComboBox() const noexcept { return m_headingComboBox; }

    // FR-13 Section 3: Character style.
    QToolButton* boldButton() const noexcept { return m_boldButton; }
    QToolButton* italicButton() const noexcept { return m_italicButton; }
    QToolButton* underlineButton() const noexcept { return m_underlineButton; }
    QToolButton* textColorButton() const noexcept { return m_textColorButton; }
    QToolButton* textColorPickerButton() const noexcept { return m_textColorPickerButton; }
    QToolButton* highlightColorButton() const noexcept { return m_highlightColorButton; }
    QToolButton* highlightColorPickerButton() const noexcept {
        return m_highlightColorPickerButton;
    }
    QColor lastTextColor() const noexcept { return m_lastTextColor; }
    QColor lastHighlightColor() const noexcept { return m_lastHighlightColor; }
    void setLastTextColor(const QColor& color);
    void setLastHighlightColor(const QColor& color);
    QToolButton* toggleCaseButton() const noexcept { return m_toggleCaseButton; }

    // FR-13 Section 4: Paragraph.
    QToolButton* alignLeftButton() const noexcept { return m_alignLeftButton; }
    QToolButton* alignCenterButton() const noexcept { return m_alignCenterButton; }
    QToolButton* alignRightButton() const noexcept { return m_alignRightButton; }
    QToolButton* alignJustifyButton() const noexcept { return m_alignJustifyButton; }
    QToolButton* decreaseIndentButton() const noexcept { return m_decreaseIndentButton; }
    QToolButton* increaseIndentButton() const noexcept { return m_increaseIndentButton; }

    // FR-13 Section 5: Lists.
    QToolButton* listButton() const noexcept { return m_listButton; }
    QMenu* listMenu() const noexcept { return m_listMenu; }
    QAction* bulletListAction() const noexcept { return m_bulletListAction; }
    QAction* arrowListAction() const noexcept { return m_arrowListAction; }
    QAction* numberedListAction() const noexcept { return m_numberedListAction; }
    QAction* removeListAction() const noexcept { return m_removeListAction; }

    // FR-16: Curated special-character picker (lazily instantiated on first open/access).
    QToolButton* specialCharButton() const noexcept { return m_specialCharButton; }
    QMenu* specialCharMenu() const noexcept { return m_specialCharMenu; }
    SpecialCharPicker* specialCharPicker() const;
    bool hasSpecialCharPicker() const noexcept { return m_specialCharPicker != nullptr; }

    // FR-13 Section 6: Text zoom.
    QToolButton* zoomOutButton() const noexcept { return m_zoomOutButton; }
    QToolButton* zoomResetButton() const noexcept { return m_zoomResetButton; }
    QToolButton* zoomInButton() const noexcept { return m_zoomInButton; }

    // FR-19: Lightweight spell-check toggle.
    QToolButton* spellCheckButton() const noexcept { return m_spellCheckButton; }
    bool isSpellCheckChecked() const noexcept;
    void setSpellCheckChecked(bool checked);

    // FR-20: Integrated toolbar search.
    QLineEdit* searchLineEdit() const noexcept { return m_searchLineEdit; }
    QToolButton* searchScopeButton() const noexcept { return m_searchScopeButton; }
    QToolButton* searchPreviousButton() const noexcept { return m_searchPrevButton; }
    QToolButton* searchNextButton() const noexcept { return m_searchNextButton; }
    QLineEdit* searchMatchIndexEdit() const noexcept { return m_searchIndexEdit; }
    QLabel* searchMatchTotalLabel() const noexcept { return m_searchTotalLabel; }
    QString searchMatchStatusText() const;
    bool isSearchNavigationVisible() const noexcept;
    SearchScope searchScope() const noexcept { return m_searchScope; }
    QString searchQuery() const;
    void setSearchScope(SearchScope scope);
    void focusSearchInput();
    void clearSearch();
    void setSearchMatchStatus(int currentIndex, int totalCount);

    // FR-07: Discreet save status indicator.
    QLabel* saveStatusLabel() const noexcept { return m_saveStatusLabel; }

    bool isPinned() const noexcept;
    void setPinned(bool pinned);
    void setZoomPercent(int percent);
    void syncFormatState(const EditorFormatState& state);
    void setSaveStatus(ste::SessionController::SaveState state,
                       const QDateTime& timestamp = QDateTime{},
                       const QString& errorMessage = QString{});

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

    void cutRequested();
    void copyRequested();
    void pasteRequested();
    void undoRequested();
    void redoRequested();

    void fontCategorySelected(ste::FontCategory category);
    void fontPointSizeSelected(int pointSize);
    void headingLevelSelected(int level);

    void boldToggled();
    void italicToggled();
    void underlineToggled();
    void textColorApplied(const QColor& color);
    void highlightColorApplied(const QColor& color);
    void textColorPickerRequested();
    void highlightColorPickerRequested();
    void toggleCaseRequested();

    void alignmentSelected(Qt::Alignment alignment);
    void decreaseIndentRequested();
    void increaseIndentRequested();

    void listStyleSelected(ste::EditorListStyle style);
    void listToggleRequested(ste::EditorListStyle style);
    void specialCharacterSelected(const QString& ch);

    void zoomOutRequested();
    void zoomResetRequested();
    void zoomInRequested();

    void spellCheckToggled(bool enabled);

    void searchQueryChanged(const QString& query, ste::SearchScope scope);
    void searchNextRequested();
    void searchPreviousRequested();
    void searchJumpToMatchRequested(int zeroBasedIndex);
    void searchCleared();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    struct ToolbarItem {
        QWidget* widget = nullptr;
        int naturalWidth = 0;
        bool isSeparator = false;
        bool isSearchGroup = false;
    };

    // Procedural icon and compact button factories (implemented in MainToolbar_Icons.cpp).
    static QIcon makeHamburgerIcon();
    static QIcon makePinIcon();
    static QIcon makeCutIcon();
    static QIcon makeCopyIcon();
    static QIcon makePasteIcon();
    static QIcon makeUndoIcon();
    static QIcon makeRedoIcon();
    static QIcon makeAlignIcon(Qt::Alignment alignment);
    static QIcon makeIndentIcon(bool increase);
    static QIcon makeListIcon();
    static QIcon makeSpecialCharIcon();
    static QIcon makeTextColorIcon(const QColor& color);
    static QIcon makeHighlightColorIcon(const QColor& color);
    static QIcon makeBoldIcon();
    static QIcon makeItalicIcon();
    static QIcon makeUnderlineIcon();
    static QIcon makeZoomOutIcon();
    static QIcon makeZoomInIcon();
    static QIcon makeDropdownArrowIcon();
    static QToolButton* makeIconButton(QWidget* parent, const QString& objectName,
                                       const QIcon& icon, const QString& tooltip,
                                       bool checkable = false);
    static QToolButton* makeTextButton(QWidget* parent, const QString& objectName,
                                       const QString& text, const QString& tooltip,
                                       bool checkable = false, int width = kCompactButtonSize);
    static QToolButton* makePickerArrowButton(QWidget* parent, const QString& objectName,
                                              const QString& tooltip);

    void addLayoutItem(QWidget* widget, bool isSeparator = false, bool isSearchGroup = false);
    void addLayoutSeparator();
    void relayoutItems();
    void updatePinButtonVisuals(bool pinned);
    void updateColorButtonIcons(const QColor& textColor, const QColor& highlightColor);
    // FR-13 section builders (implemented in MainToolbar_Sections.cpp).
    void buildBasicSection();
    void buildTypographySection();
    void buildCharacterStyleSection();
    void buildParagraphSection();
    void buildListSection();
    void buildSpecialCharSection();
    SpecialCharPicker* ensureSpecialCharPicker() const;
    void buildZoomSection();
    void buildSearchSection();
    void updateSearchScopeButtonVisuals();
    void setSearchNavigationVisible(bool visible);
    void commitSearchIndexJump();

    QWidget* m_contentHost = nullptr;
    std::vector<ToolbarItem> m_layoutItems;
    int m_rowCount = 1;
    double m_currentScale = 1.0;
    int m_lastAppliedFontPx = -1;
    int m_lastAppliedStatusFontPx = -1;
    int m_lastAppliedListMenuWidth = -1;
    bool m_relayoutInProgress = false;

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

    QToolButton* m_cutButton = nullptr;
    QToolButton* m_copyButton = nullptr;
    QToolButton* m_pasteButton = nullptr;
    QToolButton* m_undoButton = nullptr;
    QToolButton* m_redoButton = nullptr;

    QComboBox* m_fontComboBox = nullptr;
    QComboBox* m_fontSizeComboBox = nullptr;
    QComboBox* m_headingComboBox = nullptr;

    QToolButton* m_boldButton = nullptr;
    QToolButton* m_italicButton = nullptr;
    QToolButton* m_underlineButton = nullptr;
    QWidget* m_textColorContainer = nullptr;
    QToolButton* m_textColorButton = nullptr;
    QToolButton* m_textColorPickerButton = nullptr;
    QWidget* m_highlightColorContainer = nullptr;
    QToolButton* m_highlightColorButton = nullptr;
    QToolButton* m_highlightColorPickerButton = nullptr;
    QColor m_lastTextColor{0xE0, 0x52, 0x52};
    QColor m_lastHighlightColor{0x5A, 0x45, 0x00};
    QToolButton* m_toggleCaseButton = nullptr;

    QToolButton* m_alignLeftButton = nullptr;
    QToolButton* m_alignCenterButton = nullptr;
    QToolButton* m_alignRightButton = nullptr;
    QToolButton* m_alignJustifyButton = nullptr;
    QToolButton* m_decreaseIndentButton = nullptr;
    QToolButton* m_increaseIndentButton = nullptr;

    QToolButton* m_listButton = nullptr;
    QMenu* m_listMenu = nullptr;
    QAction* m_bulletListAction = nullptr;
    QAction* m_arrowListAction = nullptr;
    QAction* m_numberedListAction = nullptr;
    QAction* m_removeListAction = nullptr;
    EditorListStyle m_lastListStyle = EditorListStyle::Bullet;

    QToolButton* m_specialCharButton = nullptr;
    QMenu* m_specialCharMenu = nullptr;
    mutable SpecialCharPicker* m_specialCharPicker = nullptr;

    QToolButton* m_zoomOutButton = nullptr;
    QToolButton* m_zoomResetButton = nullptr;
    QToolButton* m_zoomInButton = nullptr;

    QToolButton* m_spellCheckButton = nullptr;

    QWidget* m_searchContainer = nullptr;
    QLineEdit* m_searchLineEdit = nullptr;
    QToolButton* m_searchScopeButton = nullptr;
    QToolButton* m_searchPrevButton = nullptr;
    QToolButton* m_searchNextButton = nullptr;
    QWidget* m_searchCountContainer = nullptr;
    QLineEdit* m_searchIndexEdit = nullptr;
    QIntValidator* m_searchIndexValidator = nullptr;
    QLabel* m_searchTotalLabel = nullptr;
    QTimer* m_searchDebounceTimer = nullptr;
    SearchScope m_searchScope = SearchScope::CurrentNode;
    int m_searchCurrentIndex = -1;
    int m_searchTotalCount = 0;
    bool m_searchNavVisible = false;
    bool m_searchForcedVisible = false;

    QLabel* m_saveStatusLabel = nullptr;
};

} // namespace ste
