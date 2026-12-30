#include "ui/ImageZoomDialog.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShortcut>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace ste {

ImageZoomDialog::ImageZoomDialog(const QImage& image, QWidget* parent)
    : QDialog(parent, Qt::Window | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint),
      m_image(image) {
    setWindowTitle(QStringLiteral("Image Viewer"));
    resize(840, 620);
    setStyleSheet(QStringLiteral("QDialog { background-color: #000000; color: #EAEAEA; }"
                                 "QScrollArea { background-color: #000000; border: none; }"
                                 "QLabel { background-color: #000000; color: #CCCCCC; }"
                                 "QPushButton { background-color: #161616; color: #EAEAEA; "
                                 "border: 1px solid #333333; padding: 3px 10px; }"
                                 "QPushButton:hover { border-color: #4DA6FF; }"));

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    auto* topBar = new QWidget(this);
    topBar->setStyleSheet(
        QStringLiteral("QWidget { background-color: #0A0A0A; border-bottom: 1px solid #222222; }"));
    auto* barLayout = new QHBoxLayout(topBar);
    barLayout->setContentsMargins(10, 6, 10, 6);
    barLayout->setSpacing(6);

    m_zoomOutButton = new QPushButton(QStringLiteral("-"), topBar);
    m_zoomOutButton->setToolTip(QStringLiteral("Zoom Out (-)"));
    connect(m_zoomOutButton, &QPushButton::clicked, this, &ImageZoomDialog::zoomOut);
    barLayout->addWidget(m_zoomOutButton);

    m_zoomInButton = new QPushButton(QStringLiteral("+"), topBar);
    m_zoomInButton->setToolTip(QStringLiteral("Zoom In (+)"));
    connect(m_zoomInButton, &QPushButton::clicked, this, &ImageZoomDialog::zoomIn);
    barLayout->addWidget(m_zoomInButton);

    m_actualSizeButton = new QPushButton(QStringLiteral("100%"), topBar);
    m_actualSizeButton->setToolTip(QStringLiteral("Actual Size (Ctrl+0)"));
    connect(m_actualSizeButton, &QPushButton::clicked, this, &ImageZoomDialog::zoomActualSize);
    barLayout->addWidget(m_actualSizeButton);

    m_fitButton = new QPushButton(QStringLiteral("Fit"), topBar);
    m_fitButton->setToolTip(QStringLiteral("Fit to Window (F)"));
    connect(m_fitButton, &QPushButton::clicked, this, &ImageZoomDialog::fitToWindow);
    barLayout->addWidget(m_fitButton);

    barLayout->addStretch(1);

    m_zoomStatusLabel = new QLabel(QStringLiteral("100%"), topBar);
    m_zoomStatusLabel->setStyleSheet(QStringLiteral("QLabel { background: transparent; }"));
    barLayout->addWidget(m_zoomStatusLabel);

    rootLayout->addWidget(topBar);

    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    m_scrollArea->setAlignment(Qt::AlignCenter);
    m_scrollArea->setWidgetResizable(false);
    m_scrollArea->viewport()->setStyleSheet(QStringLiteral("background-color: #000000;"));
    m_scrollArea->viewport()->installEventFilter(this);

    m_imageLabel = new QLabel(m_scrollArea);
    m_imageLabel->setAlignment(Qt::AlignCenter);
    m_scrollArea->setWidget(m_imageLabel);

    rootLayout->addWidget(m_scrollArea, 1);

    // Keyboard shortcuts for zooming.
    auto addShortcut = [this](const QKeySequence& seq, auto slot) {
        auto* shortcut = new QShortcut(seq, this);
        connect(shortcut, &QShortcut::activated, this, slot);
    };
    addShortcut(QKeySequence(Qt::Key_Plus), &ImageZoomDialog::zoomIn);
    addShortcut(QKeySequence(Qt::Key_Equal), &ImageZoomDialog::zoomIn);
    addShortcut(QKeySequence::ZoomIn, &ImageZoomDialog::zoomIn);
    addShortcut(QKeySequence(Qt::CTRL | Qt::Key_Equal), &ImageZoomDialog::zoomIn);
    addShortcut(QKeySequence(Qt::Key_Minus), &ImageZoomDialog::zoomOut);
    addShortcut(QKeySequence::ZoomOut, &ImageZoomDialog::zoomOut);
    addShortcut(QKeySequence(Qt::CTRL | Qt::Key_0), &ImageZoomDialog::zoomActualSize);
    addShortcut(QKeySequence(Qt::Key_F), &ImageZoomDialog::fitToWindow);

    if (!m_image.isNull()) {
        const QSize avail = size() - QSize(24, 60);
        if (m_image.width() > avail.width() || m_image.height() > avail.height()) {
            m_fitToWindow = true;
            m_zoomFactor = computeFitZoomFactor();
        } else {
            m_fitToWindow = false;
            m_zoomFactor = 1.0;
        }
    }
    updateRenderedImage();
}

double ImageZoomDialog::zoomFactor() const noexcept {
    return m_zoomFactor;
}

int ImageZoomDialog::zoomPercent() const noexcept {
    return static_cast<int>(std::lround(m_zoomFactor * 100.0));
}

bool ImageZoomDialog::isFitToWindow() const noexcept {
    return m_fitToWindow;
}

void ImageZoomDialog::setZoomFactor(double factor) {
    m_fitToWindow = false;
    m_zoomFactor = std::clamp(factor, kMinZoomFactor, kMaxZoomFactor);
    updateRenderedImage();
}

void ImageZoomDialog::zoomIn() {
    setZoomFactor(m_zoomFactor * kZoomStepFactor);
}

void ImageZoomDialog::zoomOut() {
    setZoomFactor(m_zoomFactor / kZoomStepFactor);
}

void ImageZoomDialog::zoomActualSize() {
    setZoomFactor(1.0);
}

void ImageZoomDialog::fitToWindow() {
    m_fitToWindow = true;
    m_zoomFactor = computeFitZoomFactor();
    updateRenderedImage();
}

QScrollArea* ImageZoomDialog::scrollArea() const noexcept {
    return m_scrollArea;
}

QLabel* ImageZoomDialog::zoomStatusLabel() const noexcept {
    return m_zoomStatusLabel;
}

void ImageZoomDialog::resizeEvent(QResizeEvent* event) {
    QDialog::resizeEvent(event);
    if (m_fitToWindow) {
        m_zoomFactor = computeFitZoomFactor();
        updateRenderedImage();
    }
}

bool ImageZoomDialog::eventFilter(QObject* watched, QEvent* event) {
    if (m_scrollArea != nullptr && watched == m_scrollArea->viewport() &&
        event->type() == QEvent::Wheel) {
        auto* wheelEvent = static_cast<QWheelEvent*>(event);
        if ((wheelEvent->modifiers() & Qt::ControlModifier) != 0) {
            if (wheelEvent->angleDelta().y() > 0) {
                zoomIn();
            } else if (wheelEvent->angleDelta().y() < 0) {
                zoomOut();
            }
            wheelEvent->accept();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

double ImageZoomDialog::computeFitZoomFactor() const {
    if (m_image.isNull() || m_image.width() <= 0 || m_image.height() <= 0) {
        return 1.0;
    }

    QSize viewportSize = (m_scrollArea != nullptr && m_scrollArea->viewport() != nullptr)
                             ? m_scrollArea->viewport()->size()
                             : QSize{};
    if (viewportSize.width() <= 16 || viewportSize.height() <= 16) {
        viewportSize = size() - QSize(24, 60);
    }
    const double availW = std::max(1.0, static_cast<double>(viewportSize.width() - 12));
    const double availH = std::max(1.0, static_cast<double>(viewportSize.height() - 12));
    const double raw = std::min(availW / static_cast<double>(m_image.width()),
                                availH / static_cast<double>(m_image.height()));
    return std::clamp(raw, kMinZoomFactor, kMaxZoomFactor);
}

void ImageZoomDialog::updateRenderedImage() {
    if (m_zoomStatusLabel != nullptr) {
        m_zoomStatusLabel->setText(QStringLiteral("%1%").arg(zoomPercent()));
    }
    if (m_imageLabel == nullptr) {
        return;
    }
    if (m_image.isNull()) {
        m_imageLabel->setText(QStringLiteral("No image available"));
        m_imageLabel->adjustSize();
        return;
    }

    const int targetW = std::max(1, static_cast<int>(std::lround(m_image.width() * m_zoomFactor)));
    const int targetH = std::max(1, static_cast<int>(std::lround(m_image.height() * m_zoomFactor)));
    const Qt::TransformationMode mode =
        (m_zoomFactor < 1.0) ? Qt::SmoothTransformation : Qt::FastTransformation;
    const QPixmap pixmap =
        QPixmap::fromImage(m_image.scaled(targetW, targetH, Qt::IgnoreAspectRatio, mode));
    m_imageLabel->setPixmap(pixmap);
    m_imageLabel->resize(pixmap.size());
}

} // namespace ste
