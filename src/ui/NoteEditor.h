#pragma once

#include "utils/FontRegistry.h"

#include <QTextEdit>

#include <functional>

class QContextMenuEvent;
class QMimeData;
class QMouseEvent;
class QPaintEvent;
class QShortcut;

namespace ste {

class NoteDocument;

class NoteEditor : public QTextEdit {
    Q_OBJECT

public:
    explicit NoteEditor(QWidget* parent = nullptr);

    NoteDocument* noteDocument() const noexcept;
    int zoomPercent() const noexcept;
    void setZoomPercent(int percent); // Clamped to 50..200 (default 100, step 10).
    void zoomInStep();
    void zoomOutStep();
    void resetZoom();

    void setCuratedFontCategory(FontCategory category);
    void setPromptForRichPasteEnabled(bool enabled) noexcept;
    bool promptForRichPasteEnabled() const noexcept;
    // Optional confirmation callback invoked when promptForRichPasteEnabled() is true
    // and pasted MIME data contains HTML. If unset, paste falls back to plain text.
    void setRichPasteConfirmCallback(std::function<bool()> callback);
    void jumpToBlock(int blockNumber);
    void triggerVisibleImagesLoad();

signals:
    void zoomPercentChanged(int percent);

protected:
    void insertFromMimeData(const QMimeData* source) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void applyScaledFont();

    NoteDocument* m_noteDocument = nullptr;
    QShortcut* m_redoShortcut = nullptr;
    FontCategory m_defaultFontCategory = FontCategory::SansSerif;
    qreal m_baseFontPointSize = static_cast<qreal>(kDefaultFontPointSize);
    int m_zoomPercent = kDefaultZoomPercent;
    bool m_promptForRichPasteEnabled = false;
    std::function<bool()> m_richPasteConfirmCallback;
};

} // namespace ste
