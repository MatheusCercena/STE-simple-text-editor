#include "ui/ImageCropDialog.h"

#include <QColor>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QPushButton>
#include <QRectF>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace ste {

namespace {

constexpr qreal kCanvasMarginPx = 16.0;
constexpr qreal kHandleDrawSizePx = 8.0;
constexpr qreal kHandleHitSizePx = 14.0;

QRectF centeredSquare(const QPointF& center, qreal side) {
    const qreal half = side * 0.5;
    return QRectF(center.x() - half, center.y() - half, side, side);
}

int minDimensionForImage(int imageDim) {
    return std::max(1, std::min(ImageCropDialog::kMinCropSizePx, imageDim));
}

QRect clampCropRectToImage(const QRect& rawRect, const QSize& imageSize) {
    if (!imageSize.isValid() || imageSize.isEmpty()) {
        return {};
    }

    const int imgW = imageSize.width();
    const int imgH = imageSize.height();
    const int minW = minDimensionForImage(imgW);
    const int minH = minDimensionForImage(imgH);

    QRect r = rawRect.normalized();
    int w = std::clamp(r.width(), minW, imgW);
    int h = std::clamp(r.height(), minH, imgH);
    int x = std::clamp(r.left(), 0, imgW - w);
    int y = std::clamp(r.top(), 0, imgH - h);
    return QRect(x, y, w, h);
}

QRect enforceAspectOnRect(const QRect& rect, double ratio, const QSize& imageSize) {
    QRect clamped = clampCropRectToImage(rect, imageSize);
    if (ratio <= 0.0 || !clamped.isValid()) {
        return clamped;
    }

    const int imgW = imageSize.width();
    const int imgH = imageSize.height();
    const int minW = minDimensionForImage(imgW);
    const int minH = minDimensionForImage(imgH);

    const double cx = clamped.left() + (clamped.width() * 0.5);
    const double cy = clamped.top() + (clamped.height() * 0.5);

    double w = static_cast<double>(clamped.width());
    double h = static_cast<double>(clamped.height());

    if (w / h > ratio) {
        w = h * ratio;
    } else {
        h = w / ratio;
    }

    if (w < minW) {
        w = static_cast<double>(minW);
        h = w / ratio;
    }
    if (h < minH) {
        h = static_cast<double>(minH);
        w = h * ratio;
    }

    if (w > imgW) {
        w = static_cast<double>(imgW);
        h = w / ratio;
    }
    if (h > imgH) {
        h = static_cast<double>(imgH);
        w = h * ratio;
    }

    const int finalW = std::clamp(static_cast<int>(std::lround(w)), minW, imgW);
    const int finalH = std::clamp(static_cast<int>(std::lround(h)), minH, imgH);
    const int finalX =
        std::clamp(static_cast<int>(std::lround(cx - (finalW * 0.5))), 0, imgW - finalW);
    const int finalY =
        std::clamp(static_cast<int>(std::lround(cy - (finalH * 0.5))), 0, imgH - finalH);
    return QRect(finalX, finalY, finalW, finalH);
}

} // namespace

class ImageCropDialog::CropCanvas : public QWidget {
public:
    enum class DragMode {
        None,
        Move,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight,
        Top,
        Bottom,
        Left,
        Right,
    };

    explicit CropCanvas(const QImage& sourceImage, QWidget* parent = nullptr)
        : QWidget(parent), m_sourceImage(sourceImage) {
        setMinimumSize(420, 300);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setMouseTracking(true);
        if (!m_sourceImage.isNull()) {
            m_cropRect = m_sourceImage.rect();
        }
    }

    QRect cropRect() const noexcept { return m_cropRect; }

    void setAspectRatio(double ratio) {
        m_aspectRatio = ratio;
        if (!m_sourceImage.isNull()) {
            m_cropRect = enforceAspectOnRect(m_cropRect, m_aspectRatio, m_sourceImage.size());
            notifyChanged();
            update();
        }
    }

    void setCropRect(const QRect& rect) {
        if (m_sourceImage.isNull()) {
            return;
        }
        m_cropRect = clampCropRectToImage(rect, m_sourceImage.size());
        if (m_aspectRatio > 0.0) {
            m_cropRect = enforceAspectOnRect(m_cropRect, m_aspectRatio, m_sourceImage.size());
        }
        notifyChanged();
        update();
    }

    void resetCrop() {
        if (m_sourceImage.isNull()) {
            return;
        }
        m_cropRect = m_sourceImage.rect();
        if (m_aspectRatio > 0.0) {
            m_cropRect = enforceAspectOnRect(m_cropRect, m_aspectRatio, m_sourceImage.size());
        }
        notifyChanged();
        update();
    }

    void setOnCropChanged(std::function<void()> callback) { m_onCropChanged = std::move(callback); }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.fillRect(rect(), Qt::black);

        if (m_sourceImage.isNull()) {
            painter.setPen(QColor(0x99, 0x99, 0x99));
            painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("No image available"));
            return;
        }

        const QRectF imgRect = imageDisplayRect();
        if (!imgRect.isValid()) {
            return;
        }

        painter.setRenderHint(QPainter::SmoothPixmapTransform,
                              imgRect.width() < static_cast<qreal>(m_sourceImage.width()));
        painter.drawImage(imgRect, m_sourceImage);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);

        const QRectF cropCanvasRect = imageToCanvasRect(m_cropRect, imgRect);

        // Darkened exterior mask outside the active crop region.
        const QColor maskColor(0, 0, 0, 168);
        painter.fillRect(QRectF(imgRect.left(), imgRect.top(), imgRect.width(),
                                std::max<qreal>(0.0, cropCanvasRect.top() - imgRect.top())),
                         maskColor);
        painter.fillRect(QRectF(imgRect.left(), cropCanvasRect.bottom(), imgRect.width(),
                                std::max<qreal>(0.0, imgRect.bottom() - cropCanvasRect.bottom())),
                         maskColor);
        painter.fillRect(QRectF(imgRect.left(), cropCanvasRect.top(),
                                std::max<qreal>(0.0, cropCanvasRect.left() - imgRect.left()),
                                cropCanvasRect.height()),
                         maskColor);
        painter.fillRect(QRectF(cropCanvasRect.right(), cropCanvasRect.top(),
                                std::max<qreal>(0.0, imgRect.right() - cropCanvasRect.right()),
                                cropCanvasRect.height()),
                         maskColor);

        // Subtle rule-of-thirds guide lines.
        QPen gridPen(QColor(255, 255, 255, 70), 1.0);
        gridPen.setCosmetic(true);
        painter.setPen(gridPen);
        const qreal thirdW = cropCanvasRect.width() / 3.0;
        const qreal thirdH = cropCanvasRect.height() / 3.0;
        painter.drawLine(QPointF(cropCanvasRect.left() + thirdW, cropCanvasRect.top()),
                         QPointF(cropCanvasRect.left() + thirdW, cropCanvasRect.bottom()));
        painter.drawLine(QPointF(cropCanvasRect.left() + (2.0 * thirdW), cropCanvasRect.top()),
                         QPointF(cropCanvasRect.left() + (2.0 * thirdW), cropCanvasRect.bottom()));
        painter.drawLine(QPointF(cropCanvasRect.left(), cropCanvasRect.top() + thirdH),
                         QPointF(cropCanvasRect.right(), cropCanvasRect.top() + thirdH));
        painter.drawLine(QPointF(cropCanvasRect.left(), cropCanvasRect.top() + (2.0 * thirdH)),
                         QPointF(cropCanvasRect.right(), cropCanvasRect.top() + (2.0 * thirdH)));

        // Crisp crop border.
        const QColor accentColor(0x4D, 0xA6, 0xFF);
        QPen borderPen(accentColor, 2.0);
        borderPen.setCosmetic(true);
        painter.setPen(borderPen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(cropCanvasRect.adjusted(0.5, 0.5, -0.5, -0.5));

        // 8 crisp non-animated handles (4 corners + 4 edge midpoints).
        QPen handlePen(accentColor, 1.0);
        handlePen.setCosmetic(true);
        painter.setPen(handlePen);
        painter.setBrush(Qt::white);
        for (const auto& [mode, center] : handlePositions(cropCanvasRect)) {
            (void)mode;
            painter.drawRect(centeredSquare(center, kHandleDrawSizePx));
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event == nullptr || event->button() != Qt::LeftButton || m_sourceImage.isNull()) {
            QWidget::mousePressEvent(event);
            return;
        }

        const QRectF imgRect = imageDisplayRect();
        const QRectF cropCanvasRect = imageToCanvasRect(m_cropRect, imgRect);
        m_dragMode = hitTestDragMode(cropCanvasRect, event->position());
        if (m_dragMode != DragMode::None) {
            m_dragStartCanvasPos = event->position();
            m_dragOriginCropRect = m_cropRect;
            updateCursorForMode(m_dragMode);
            event->accept();
            return;
        }

        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (event == nullptr || m_sourceImage.isNull()) {
            QWidget::mouseMoveEvent(event);
            return;
        }

        const QRectF imgRect = imageDisplayRect();
        if (!imgRect.isValid()) {
            return;
        }

        if (m_dragMode == DragMode::None) {
            const QRectF cropCanvasRect = imageToCanvasRect(m_cropRect, imgRect);
            updateCursorForMode(hitTestDragMode(cropCanvasRect, event->position()));
            return;
        }

        applyDrag(event->position(), imgRect);
        notifyChanged();
        update();
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event != nullptr && event->button() == Qt::LeftButton && m_dragMode != DragMode::None) {
            m_dragMode = DragMode::None;
            const QRectF imgRect = imageDisplayRect();
            const QRectF cropCanvasRect = imageToCanvasRect(m_cropRect, imgRect);
            updateCursorForMode(hitTestDragMode(cropCanvasRect, event->position()));
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

private:
    QRectF imageDisplayRect() const {
        if (m_sourceImage.isNull() || m_sourceImage.width() <= 0 || m_sourceImage.height() <= 0) {
            return {};
        }

        const QRectF avail = QRectF(rect()).adjusted(kCanvasMarginPx, kCanvasMarginPx,
                                                     -kCanvasMarginPx, -kCanvasMarginPx);
        if (avail.width() <= 1.0 || avail.height() <= 1.0) {
            return {};
        }

        const qreal imgW = static_cast<qreal>(m_sourceImage.width());
        const qreal imgH = static_cast<qreal>(m_sourceImage.height());
        const qreal scale = std::min(avail.width() / imgW, avail.height() / imgH);
        const qreal dispW = imgW * scale;
        const qreal dispH = imgH * scale;
        const qreal left = avail.left() + ((avail.width() - dispW) * 0.5);
        const qreal top = avail.top() + ((avail.height() - dispH) * 0.5);
        return QRectF(left, top, dispW, dispH);
    }

    QRectF imageToCanvasRect(const QRect& imgCrop, const QRectF& imgDisplayRect) const {
        const qreal scaleX = imgDisplayRect.width() / static_cast<qreal>(m_sourceImage.width());
        const qreal scaleY = imgDisplayRect.height() / static_cast<qreal>(m_sourceImage.height());
        return QRectF(imgDisplayRect.left() + (static_cast<qreal>(imgCrop.left()) * scaleX),
                      imgDisplayRect.top() + (static_cast<qreal>(imgCrop.top()) * scaleY),
                      static_cast<qreal>(imgCrop.width()) * scaleX,
                      static_cast<qreal>(imgCrop.height()) * scaleY);
    }

    static std::array<std::pair<DragMode, QPointF>, 8> handlePositions(const QRectF& cropRect) {
        const qreal midX = cropRect.center().x();
        const qreal midY = cropRect.center().y();
        return {{
            {DragMode::TopLeft, cropRect.topLeft()},
            {DragMode::TopRight, cropRect.topRight()},
            {DragMode::BottomLeft, cropRect.bottomLeft()},
            {DragMode::BottomRight, cropRect.bottomRight()},
            {DragMode::Top, QPointF(midX, cropRect.top())},
            {DragMode::Bottom, QPointF(midX, cropRect.bottom())},
            {DragMode::Left, QPointF(cropRect.left(), midY)},
            {DragMode::Right, QPointF(cropRect.right(), midY)},
        }};
    }

    static DragMode hitTestDragMode(const QRectF& cropCanvasRect, const QPointF& pos) {
        for (const auto& [mode, center] : handlePositions(cropCanvasRect)) {
            if (centeredSquare(center, kHandleHitSizePx).contains(pos)) {
                return mode;
            }
        }
        if (cropCanvasRect.contains(pos)) {
            return DragMode::Move;
        }
        return DragMode::None;
    }

    void updateCursorForMode(DragMode mode) {
        switch (mode) {
        case DragMode::TopLeft:
        case DragMode::BottomRight:
            setCursor(Qt::SizeFDiagCursor);
            break;
        case DragMode::TopRight:
        case DragMode::BottomLeft:
            setCursor(Qt::SizeBDiagCursor);
            break;
        case DragMode::Top:
        case DragMode::Bottom:
            setCursor(Qt::SizeVerCursor);
            break;
        case DragMode::Left:
        case DragMode::Right:
            setCursor(Qt::SizeHorCursor);
            break;
        case DragMode::Move:
            setCursor(Qt::SizeAllCursor);
            break;
        case DragMode::None:
            setCursor(Qt::ArrowCursor);
            break;
        }
    }

    void applyDrag(const QPointF& canvasPos, const QRectF& imgDisplayRect) {
        const int imgW = m_sourceImage.width();
        const int imgH = m_sourceImage.height();
        const int minW = minDimensionForImage(imgW);
        const int minH = minDimensionForImage(imgH);

        const qreal invScaleX = static_cast<qreal>(imgW) / imgDisplayRect.width();
        const qreal invScaleY = static_cast<qreal>(imgH) / imgDisplayRect.height();
        const int dx =
            static_cast<int>(std::lround((canvasPos.x() - m_dragStartCanvasPos.x()) * invScaleX));
        const int dy =
            static_cast<int>(std::lround((canvasPos.y() - m_dragStartCanvasPos.y()) * invScaleY));

        const QRect orig = m_dragOriginCropRect;
        const int origLeft = orig.left();
        const int origTop = orig.top();
        const int origRight = orig.left() + orig.width();
        const int origBottom = orig.top() + orig.height();

        if (m_dragMode == DragMode::Move) {
            const int newX = std::clamp(origLeft + dx, 0, imgW - orig.width());
            const int newY = std::clamp(origTop + dy, 0, imgH - orig.height());
            m_cropRect = QRect(newX, newY, orig.width(), orig.height());
            return;
        }

        if (m_aspectRatio <= 0.0) {
            int left = origLeft;
            int top = origTop;
            int right = origRight;
            int bottom = origBottom;

            if (m_dragMode == DragMode::Left || m_dragMode == DragMode::TopLeft ||
                m_dragMode == DragMode::BottomLeft) {
                left = std::clamp(origLeft + dx, 0, right - minW);
            }
            if (m_dragMode == DragMode::Right || m_dragMode == DragMode::TopRight ||
                m_dragMode == DragMode::BottomRight) {
                right = std::clamp(origRight + dx, left + minW, imgW);
            }
            if (m_dragMode == DragMode::Top || m_dragMode == DragMode::TopLeft ||
                m_dragMode == DragMode::TopRight) {
                top = std::clamp(origTop + dy, 0, bottom - minH);
            }
            if (m_dragMode == DragMode::Bottom || m_dragMode == DragMode::BottomLeft ||
                m_dragMode == DragMode::BottomRight) {
                bottom = std::clamp(origBottom + dy, top + minH, imgH);
            }

            m_cropRect = QRect(left, top, right - left, bottom - top);
            return;
        }

        // Aspect-ratio constrained resize anchored to the opposite corner or edge center.
        const double ratio = m_aspectRatio;
        const double minConstrainedW = std::max(static_cast<double>(minW), minH * ratio);
        const double minConstrainedH = std::max(static_cast<double>(minH), minW / ratio);

        auto fitWidth = [&](double desiredW, double maxW, double maxH) -> std::pair<int, int> {
            const double limitW = std::min(maxW, maxH * ratio);
            const double clampedW = std::clamp(desiredW, std::min(minConstrainedW, limitW), limitW);
            const double clampedH = clampedW / ratio;
            const int w = std::clamp(static_cast<int>(std::lround(clampedW)), minW, imgW);
            const int h = std::clamp(static_cast<int>(std::lround(clampedH)), minH, imgH);
            return {w, h};
        };

        auto fitHeight = [&](double desiredH, double maxW, double maxH) -> std::pair<int, int> {
            const double limitH = std::min(maxH, maxW / ratio);
            const double clampedH = std::clamp(desiredH, std::min(minConstrainedH, limitH), limitH);
            const double clampedW = clampedH * ratio;
            const int w = std::clamp(static_cast<int>(std::lround(clampedW)), minW, imgW);
            const int h = std::clamp(static_cast<int>(std::lround(clampedH)), minH, imgH);
            return {w, h};
        };

        switch (m_dragMode) {
        case DragMode::BottomRight: {
            const double rawW = static_cast<double>(orig.width() + dx);
            const double rawH = static_cast<double>(orig.height() + dy);
            const bool driveByW =
                std::abs(rawW - orig.width()) >= std::abs((rawH * ratio) - orig.width());
            const auto [w, h] = driveByW ? fitWidth(rawW, imgW - origLeft, imgH - origTop)
                                         : fitHeight(rawH, imgW - origLeft, imgH - origTop);
            m_cropRect = QRect(origLeft, origTop, w, h);
            break;
        }
        case DragMode::BottomLeft: {
            const double rawW = static_cast<double>(orig.width() - dx);
            const double rawH = static_cast<double>(orig.height() + dy);
            const bool driveByW =
                std::abs(rawW - orig.width()) >= std::abs((rawH * ratio) - orig.width());
            const auto [w, h] = driveByW ? fitWidth(rawW, origRight, imgH - origTop)
                                         : fitHeight(rawH, origRight, imgH - origTop);
            m_cropRect = QRect(origRight - w, origTop, w, h);
            break;
        }
        case DragMode::TopRight: {
            const double rawW = static_cast<double>(orig.width() + dx);
            const double rawH = static_cast<double>(orig.height() - dy);
            const bool driveByW =
                std::abs(rawW - orig.width()) >= std::abs((rawH * ratio) - orig.width());
            const auto [w, h] = driveByW ? fitWidth(rawW, imgW - origLeft, origBottom)
                                         : fitHeight(rawH, imgW - origLeft, origBottom);
            m_cropRect = QRect(origLeft, origBottom - h, w, h);
            break;
        }
        case DragMode::TopLeft: {
            const double rawW = static_cast<double>(orig.width() - dx);
            const double rawH = static_cast<double>(orig.height() - dy);
            const bool driveByW =
                std::abs(rawW - orig.width()) >= std::abs((rawH * ratio) - orig.width());
            const auto [w, h] = driveByW ? fitWidth(rawW, origRight, origBottom)
                                         : fitHeight(rawH, origRight, origBottom);
            m_cropRect = QRect(origRight - w, origBottom - h, w, h);
            break;
        }
        case DragMode::Right: {
            const double cy = origTop + (orig.height() * 0.5);
            const auto [w, h] = fitWidth(static_cast<double>(orig.width() + dx), imgW - origLeft,
                                         static_cast<double>(imgH));
            const int y = std::clamp(static_cast<int>(std::lround(cy - (h * 0.5))), 0, imgH - h);
            m_cropRect = QRect(origLeft, y, w, h);
            break;
        }
        case DragMode::Left: {
            const double cy = origTop + (orig.height() * 0.5);
            const auto [w, h] = fitWidth(static_cast<double>(orig.width() - dx), origRight,
                                         static_cast<double>(imgH));
            const int y = std::clamp(static_cast<int>(std::lround(cy - (h * 0.5))), 0, imgH - h);
            m_cropRect = QRect(origRight - w, y, w, h);
            break;
        }
        case DragMode::Bottom: {
            const double cx = origLeft + (orig.width() * 0.5);
            const auto [w, h] = fitHeight(static_cast<double>(orig.height() + dy),
                                          static_cast<double>(imgW), imgH - origTop);
            const int x = std::clamp(static_cast<int>(std::lround(cx - (w * 0.5))), 0, imgW - w);
            m_cropRect = QRect(x, origTop, w, h);
            break;
        }
        case DragMode::Top: {
            const double cx = origLeft + (orig.width() * 0.5);
            const auto [w, h] = fitHeight(static_cast<double>(orig.height() - dy),
                                          static_cast<double>(imgW), origBottom);
            const int x = std::clamp(static_cast<int>(std::lround(cx - (w * 0.5))), 0, imgW - w);
            m_cropRect = QRect(x, origBottom - h, w, h);
            break;
        }
        case DragMode::Move:
        case DragMode::None:
            break;
        }
    }

    void notifyChanged() {
        if (m_onCropChanged) {
            m_onCropChanged();
        }
    }

    QImage m_sourceImage;
    QRect m_cropRect;
    double m_aspectRatio = 0.0;
    DragMode m_dragMode = DragMode::None;
    QPointF m_dragStartCanvasPos;
    QRect m_dragOriginCropRect;
    std::function<void()> m_onCropChanged;
};

ImageCropDialog::ImageCropDialog(const QImage& sourceImage, QWidget* parent)
    : QDialog(parent), m_sourceImage(sourceImage) {
    setWindowTitle(QStringLiteral("Edit / Crop Image"));
    setModal(true);
    resize(720, 520);
    setStyleSheet(QStringLiteral("QDialog { background-color: #000000; color: #EAEAEA; }"
                                 "QLabel { color: #CCCCCC; }"
                                 "QComboBox, QPushButton { background-color: #161616; "
                                 "color: #EAEAEA; border: 1px solid #333333; padding: 4px 10px; }"
                                 "QPushButton:hover, QComboBox:hover { border-color: #4DA6FF; }"
                                 "QPushButton:default { border-color: #4DA6FF; }"));

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_canvas = new CropCanvas(m_sourceImage, this);
    m_canvas->setOnCropChanged([this]() { updateDimensionsLabel(); });
    rootLayout->addWidget(m_canvas, 1);

    auto* controlsBar = new QWidget(this);
    controlsBar->setStyleSheet(
        QStringLiteral("QWidget { background-color: #0E0E0E; border-top: 1px solid #242424; }"));
    auto* barLayout = new QHBoxLayout(controlsBar);
    barLayout->setContentsMargins(12, 8, 12, 8);
    barLayout->setSpacing(8);

    auto* aspectLabel = new QLabel(QStringLiteral("Aspect ratio:"), controlsBar);
    barLayout->addWidget(aspectLabel);

    m_aspectCombo = new QComboBox(controlsBar);
    m_aspectCombo->addItem(QStringLiteral("Free"), static_cast<int>(CropAspectPreset::Free));
    m_aspectCombo->addItem(QStringLiteral("Original"),
                           static_cast<int>(CropAspectPreset::Original));
    m_aspectCombo->addItem(QStringLiteral("1:1"), static_cast<int>(CropAspectPreset::Square1x1));
    m_aspectCombo->addItem(QStringLiteral("4:3"), static_cast<int>(CropAspectPreset::Standard4x3));
    m_aspectCombo->addItem(QStringLiteral("16:9"), static_cast<int>(CropAspectPreset::Wide16x9));
    connect(m_aspectCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index < 0) {
            return;
        }
        const auto preset = static_cast<CropAspectPreset>(m_aspectCombo->itemData(index).toInt());
        m_aspectPreset = preset;
        m_canvas->setAspectRatio(aspectRatioForPreset(preset));
    });
    barLayout->addWidget(m_aspectCombo);

    m_dimensionsLabel = new QLabel(controlsBar);
    barLayout->addSpacing(8);
    barLayout->addWidget(m_dimensionsLabel);
    barLayout->addStretch(1);

    m_resetButton = new QPushButton(QStringLiteral("Reset"), controlsBar);
    connect(m_resetButton, &QPushButton::clicked, this, &ImageCropDialog::resetCrop);
    barLayout->addWidget(m_resetButton);

    m_cancelButton = new QPushButton(QStringLiteral("Cancel"), controlsBar);
    connect(m_cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    barLayout->addWidget(m_cancelButton);

    m_applyButton = new QPushButton(QStringLiteral("Apply"), controlsBar);
    m_applyButton->setDefault(true);
    m_applyButton->setEnabled(!m_sourceImage.isNull());
    connect(m_applyButton, &QPushButton::clicked, this, &QDialog::accept);
    barLayout->addWidget(m_applyButton);

    rootLayout->addWidget(controlsBar);
    updateDimensionsLabel();
}

QRect ImageCropDialog::cropRect() const noexcept {
    return m_canvas != nullptr ? m_canvas->cropRect() : QRect{};
}

QImage ImageCropDialog::croppedImage() const {
    if (m_sourceImage.isNull()) {
        return {};
    }
    const QRect clamped = clampCropRectToImage(cropRect(), m_sourceImage.size());
    if (!clamped.isValid()) {
        return {};
    }
    return m_sourceImage.copy(clamped);
}

CropAspectPreset ImageCropDialog::aspectPreset() const noexcept {
    return m_aspectPreset;
}

void ImageCropDialog::setAspectPreset(CropAspectPreset preset) {
    m_aspectPreset = preset;
    if (m_aspectCombo != nullptr) {
        const int idx = m_aspectCombo->findData(static_cast<int>(preset));
        if (idx >= 0 && m_aspectCombo->currentIndex() != idx) {
            m_aspectCombo->setCurrentIndex(idx);
            return;
        }
    }
    if (m_canvas != nullptr) {
        m_canvas->setAspectRatio(aspectRatioForPreset(preset));
    }
}

void ImageCropDialog::setCropRect(const QRect& rect) {
    if (m_canvas != nullptr) {
        m_canvas->setCropRect(rect);
    }
}

void ImageCropDialog::resetCrop() {
    m_aspectPreset = CropAspectPreset::Free;
    if (m_aspectCombo != nullptr) {
        const int idx = m_aspectCombo->findData(static_cast<int>(CropAspectPreset::Free));
        if (idx >= 0) {
            m_aspectCombo->setCurrentIndex(idx);
        }
    }
    if (m_canvas != nullptr) {
        m_canvas->setAspectRatio(0.0);
        m_canvas->resetCrop();
    }
}

QComboBox* ImageCropDialog::aspectComboBox() const noexcept {
    return m_aspectCombo;
}

QWidget* ImageCropDialog::canvasWidget() const noexcept {
    return m_canvas;
}

void ImageCropDialog::updateDimensionsLabel() {
    if (m_dimensionsLabel == nullptr) {
        return;
    }
    const QRect r = cropRect();
    if (!r.isValid()) {
        m_dimensionsLabel->setText(QStringLiteral("0 x 0 px"));
        return;
    }
    m_dimensionsLabel->setText(QStringLiteral("%1 x %2 px").arg(r.width()).arg(r.height()));
}

double ImageCropDialog::aspectRatioForPreset(CropAspectPreset preset) const noexcept {
    switch (preset) {
    case CropAspectPreset::Free:
        return 0.0;
    case CropAspectPreset::Original:
        if (!m_sourceImage.isNull() && m_sourceImage.height() > 0) {
            return static_cast<double>(m_sourceImage.width()) /
                   static_cast<double>(m_sourceImage.height());
        }
        return 0.0;
    case CropAspectPreset::Square1x1:
        return 1.0;
    case CropAspectPreset::Standard4x3:
        return 4.0 / 3.0;
    case CropAspectPreset::Wide16x9:
        return 16.0 / 9.0;
    }
    return 0.0;
}

} // namespace ste
