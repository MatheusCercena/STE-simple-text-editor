#include "ui/MainToolbar.h"

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QToolButton>
#include <QWidget>

#include <array>
#include <cstddef>

namespace ste {

namespace {

constexpr qreal kBaseIconGrid = 16.0;
constexpr int kPickerArrowButtonWidth = 14;

QPixmap makeIconPixmap() {
    QPixmap pixmap(MainToolbar::kIconLogicalSize, MainToolbar::kIconLogicalSize);
    pixmap.fill(Qt::transparent);
    return pixmap;
}

void scaleIconPainter(QPainter& p) {
    const qreal scale = static_cast<qreal>(MainToolbar::kIconLogicalSize) / kBaseIconGrid;
    p.scale(scale, scale);
}

QPen whitePen(qreal width = 1.4) {
    QPen pen(QColor(Qt::white));
    pen.setWidthF(width);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    return pen;
}

} // namespace

QIcon MainToolbar::makeHamburgerIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    scaleIconPainter(p);
    p.setPen(whitePen(1.6));
    p.drawLine(QPointF(2.5, 4.0), QPointF(13.5, 4.0));
    p.drawLine(QPointF(2.5, 8.0), QPointF(13.5, 8.0));
    p.drawLine(QPointF(2.5, 12.0), QPointF(13.5, 12.0));
    return QIcon(pixmap);
}

QIcon MainToolbar::makePinIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    p.setPen(whitePen(1.4));
    p.drawLine(QPointF(5.0, 3.0), QPointF(11.0, 3.0));
    p.drawLine(QPointF(6.2, 3.0), QPointF(5.5, 8.5));
    p.drawLine(QPointF(9.8, 3.0), QPointF(10.5, 8.5));
    p.drawLine(QPointF(3.5, 8.5), QPointF(12.5, 8.5));
    p.drawLine(QPointF(8.0, 8.5), QPointF(8.0, 13.5));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeCutIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    p.setPen(whitePen(1.3));
    p.drawEllipse(QPointF(4.5, 11.5), 2.0, 2.0);
    p.drawEllipse(QPointF(11.5, 11.5), 2.0, 2.0);
    p.drawLine(QPointF(5.8, 9.8), QPointF(12.0, 3.0));
    p.drawLine(QPointF(10.2, 9.8), QPointF(4.0, 3.0));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeCopyIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    scaleIconPainter(p);
    p.setPen(whitePen(1.3));
    p.drawRect(QRectF(5.5, 4.5, 7.0, 8.5));
    p.drawLine(QPointF(3.5, 2.5), QPointF(10.0, 2.5));
    p.drawLine(QPointF(3.5, 2.5), QPointF(3.5, 10.5));
    return QIcon(pixmap);
}

QIcon MainToolbar::makePasteIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    scaleIconPainter(p);
    p.setPen(whitePen(1.3));
    p.drawRect(QRectF(3.5, 4.0, 9.0, 9.5));
    p.drawRect(QRectF(6.0, 2.2, 4.0, 2.5));
    p.drawLine(QPointF(5.5, 8.0), QPointF(10.5, 8.0));
    p.drawLine(QPointF(5.5, 10.5), QPointF(9.0, 10.5));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeUndoIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    p.setPen(whitePen(1.4));
    p.drawLine(QPointF(3.5, 6.5), QPointF(9.5, 6.5));
    p.drawLine(QPointF(3.5, 6.5), QPointF(6.0, 4.0));
    p.drawLine(QPointF(3.5, 6.5), QPointF(6.0, 9.0));
    p.drawArc(QRectF(6.5, 6.5, 6.0, 5.5), 90 * 16, -180 * 16);
    p.drawLine(QPointF(6.5, 12.0), QPointF(9.5, 12.0));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeRedoIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    p.setPen(whitePen(1.4));
    p.drawLine(QPointF(12.5, 6.5), QPointF(6.5, 6.5));
    p.drawLine(QPointF(12.5, 6.5), QPointF(10.0, 4.0));
    p.drawLine(QPointF(12.5, 6.5), QPointF(10.0, 9.0));
    p.drawArc(QRectF(3.5, 6.5, 6.0, 5.5), 90 * 16, 180 * 16);
    p.drawLine(QPointF(6.5, 12.0), QPointF(9.5, 12.0));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeAlignIcon(Qt::Alignment alignment) {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    scaleIconPainter(p);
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
            x1 = (kBaseIconGrid - widths[i]) / 2.0;
        } else if (alignment == Qt::AlignRight) {
            x1 = kBaseIconGrid - 2.5 - widths[i];
        }
        p.drawLine(QPointF(x1, ys[i]), QPointF(x1 + widths[i], ys[i]));
    }
    return QIcon(pixmap);
}

QIcon MainToolbar::makeIndentIcon(bool increase) {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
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

QIcon MainToolbar::makeListIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    p.setPen(whitePen(1.4));
    p.setBrush(QColor(Qt::white));
    for (const qreal y : {4.0, 8.0, 12.0}) {
        p.drawEllipse(QPointF(3.2, y), 1.0, 1.0);
        p.drawLine(QPointF(6.5, y), QPointF(13.5, y));
    }
    return QIcon(pixmap);
}

QIcon MainToolbar::makeSpecialCharIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    QFont font = p.font();
    font.setPixelSize(13);
    p.setFont(font);
    p.setPen(QColor(Qt::white));
    p.drawText(QRectF(0, 0, kBaseIconGrid, kBaseIconGrid), Qt::AlignCenter,
               QStringLiteral("\u03A9"));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeTextColorIcon(const QColor& color) {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    QFont font = p.font();
    font.setBold(true);
    font.setPixelSize(11);
    p.setFont(font);
    p.setPen(QColor(Qt::white));
    p.drawText(QRectF(0, 0, kBaseIconGrid, 12), Qt::AlignCenter, QStringLiteral("A"));
    const QColor barColor = color.isValid() ? color : QColor(Qt::white);
    p.fillRect(QRectF(2.5, 12.5, 11.0, 2.5), barColor);
    return QIcon(pixmap);
}

QIcon MainToolbar::makeHighlightColorIcon(const QColor& color) {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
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

QIcon MainToolbar::makeBoldIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    QFont font = p.font();
    font.setBold(true);
    font.setPixelSize(14);
    p.setFont(font);
    p.setPen(QColor(Qt::white));
    p.drawText(QRectF(0, 0, kBaseIconGrid, kBaseIconGrid), Qt::AlignCenter, QStringLiteral("B"));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeItalicIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    p.setPen(whitePen(1.6));
    p.drawLine(QPointF(6.5, 3.0), QPointF(11.5, 3.0));
    p.drawLine(QPointF(9.0, 3.0), QPointF(7.0, 13.0));
    p.drawLine(QPointF(4.5, 13.0), QPointF(9.5, 13.0));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeUnderlineIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    QFont font = p.font();
    font.setPixelSize(13);
    p.setFont(font);
    p.setPen(QColor(Qt::white));
    p.drawText(QRectF(0, 0, kBaseIconGrid, 12.5), Qt::AlignCenter, QStringLiteral("U"));
    p.setPen(whitePen(1.5));
    p.drawLine(QPointF(3.5, 13.5), QPointF(12.5, 13.5));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeZoomOutIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    p.setPen(whitePen(1.8));
    p.drawLine(QPointF(3.0, 8.0), QPointF(13.0, 8.0));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeZoomInIcon() {
    QPixmap pixmap = makeIconPixmap();
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    scaleIconPainter(p);
    p.setPen(whitePen(1.8));
    p.drawLine(QPointF(3.0, 8.0), QPointF(13.0, 8.0));
    p.drawLine(QPointF(8.0, 3.0), QPointF(8.0, 13.0));
    return QIcon(pixmap);
}

QIcon MainToolbar::makeDropdownArrowIcon() {
    QPixmap pixmap(10, 16);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(whitePen(1.3));
    p.drawLine(QPointF(2.0, 6.5), QPointF(5.0, 9.5));
    p.drawLine(QPointF(5.0, 9.5), QPointF(8.0, 6.5));
    return QIcon(pixmap);
}

QToolButton* MainToolbar::makeIconButton(QWidget* parent, const QString& objectName,
                                         const QIcon& icon, const QString& tooltip,
                                         bool checkable) {
    auto* button = new QToolButton(parent);
    button->setObjectName(objectName);
    button->setIcon(icon);
    button->setIconSize(QSize(kIconLogicalSize, kIconLogicalSize));
    button->setToolTip(tooltip);
    button->setAccessibleName(tooltip);
    button->setCheckable(checkable);
    button->setAutoRaise(true);
    button->setFixedSize(kCompactButtonSize, kCompactButtonSize);
    return button;
}

QToolButton* MainToolbar::makeTextButton(QWidget* parent, const QString& objectName,
                                         const QString& text, const QString& tooltip,
                                         bool checkable, int width) {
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

QToolButton* MainToolbar::makePickerArrowButton(QWidget* parent, const QString& objectName,
                                                const QString& tooltip) {
    auto* button = new QToolButton(parent);
    button->setObjectName(objectName);
    button->setIcon(makeDropdownArrowIcon());
    button->setIconSize(QSize(10, 16));
    button->setToolTip(tooltip);
    button->setAccessibleName(tooltip);
    button->setAutoRaise(true);
    button->setFixedSize(kPickerArrowButtonWidth, kCompactButtonSize);
    return button;
}

} // namespace ste
