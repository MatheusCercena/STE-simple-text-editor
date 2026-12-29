#pragma once

#include "app/SessionController.h"
#include "ui/NoteEditor.h"

#include <QColor>
#include <QDateTime>
#include <QString>
#include <QToolBar>
#include <Qt>

class QAction;
class QComboBox;
class QLabel;
class QMenu;
class QToolButton;
class QWidget;

namespace ste {

class MainToolbar : public QToolBar {
    Q_OBJECT

public:
    explicit MainToolbar(QWidget* parent = nullptr);

    // Navigation / global controls (FR-02, FR-05).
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

    // FR-13 Section 1: Basic actions.
    QToolButton* cutButton() const noexcept;
    QToolButton* copyButton() const noexcept;
    QToolButton* pasteButton() const noexcept;
    QToolButton* undoButton() const noexcept;
    QToolButton* redoButton() const noexcept;

    // FR-13 Section 2: Typography.
    QComboBox* fontComboBox() const noexcept;
    QComboBox* fontSizeComboBox() const noexcept;
    QComboBox* headingComboBox() const noexcept;

    // FR-13 Section 3: Character style.
    QToolButton* boldButton() const noexcept;
    QToolButton* italicButton() const noexcept;
    QToolButton* underlineButton() const noexcept;
    QToolButton* textColorButton() const noexcept;
    QToolButton* highlightColorButton() const noexcept;
    QToolButton* toggleCaseButton() const noexcept;

    // FR-13 Section 4: Paragraph.
    QToolButton* alignLeftButton() const noexcept;
    QToolButton* alignCenterButton() const noexcept;
    QToolButton* alignRightButton() const noexcept;
    QToolButton* alignJustifyButton() const noexcept;
    QToolButton* decreaseIndentButton() const noexcept;
    QToolButton* increaseIndentButton() const noexcept;

    // FR-13 Section 5: Lists.
    QToolButton* listButton() const noexcept;
    QMenu* listMenu() const noexcept;
    QAction* bulletListAction() const noexcept;
    QAction* arrowListAction() const noexcept;
    QAction* numberedListAction() const noexcept;
    QAction* removeListAction() const noexcept;

    // FR-13 Section 6: Text zoom.
    QToolButton* zoomOutButton() const noexcept;
    QToolButton* zoomResetButton() const noexcept;
    QToolButton* zoomInButton() const noexcept;

    // FR-07: Discreet save status indicator.
    QLabel* saveStatusLabel() const noexcept;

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
    void textColorPickerRequested();
    void highlightColorPickerRequested();
    void toggleCaseRequested();

    void alignmentSelected(Qt::Alignment alignment);
    void decreaseIndentRequested();
    void increaseIndentRequested();

    void listStyleSelected(ste::EditorListStyle style);
    void listToggleRequested(ste::EditorListStyle style);

    void zoomOutRequested();
    void zoomResetRequested();
    void zoomInRequested();

private:
    void updatePinButtonVisuals(bool pinned);
    void updateColorButtonIcons(const QColor& textColor, const QColor& highlightColor);
    void buildBasicSection();
    void buildTypographySection();
    void buildCharacterStyleSection();
    void buildParagraphSection();
    void buildListSection();
    void buildZoomSection();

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
    QToolButton* m_textColorButton = nullptr;
    QToolButton* m_highlightColorButton = nullptr;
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

    QToolButton* m_zoomOutButton = nullptr;
    QToolButton* m_zoomResetButton = nullptr;
    QToolButton* m_zoomInButton = nullptr;

    QLabel* m_saveStatusLabel = nullptr;
};

} // namespace ste
