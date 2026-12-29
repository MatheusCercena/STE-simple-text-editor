#pragma once

#include <QTextEdit>

class QContextMenuEvent;
class QMimeData;
class QMouseEvent;
class QPaintEvent;

namespace ste {

class NoteEditor : public QTextEdit {
    Q_OBJECT

public:
    explicit NoteEditor(QWidget* parent = nullptr);

    void setZoomPercent(int percent); // 50..200
    void jumpToBlock(int blockNumber);
    void triggerVisibleImagesLoad();

protected:
    void insertFromMimeData(const QMimeData* source) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
};

} // namespace ste
