#pragma once

#include <QDialog>
#include <QImage>

class QEvent;
class QLabel;
class QPushButton;
class QResizeEvent;
class QScrollArea;

namespace ste {

// Separate pure-black scrollable window for zoomed viewing of stored WebP images (FR-22, NFR-14).
class ImageZoomDialog : public QDialog {
    Q_OBJECT

public:
    static constexpr double kMinZoomFactor = 0.10;
    static constexpr double kMaxZoomFactor = 8.00;
    static constexpr double kZoomStepFactor = 1.25;

    explicit ImageZoomDialog(const QImage& image, QWidget* parent = nullptr);

    double zoomFactor() const noexcept;
    int zoomPercent() const noexcept;
    bool isFitToWindow() const noexcept;

    void setZoomFactor(double factor);
    void zoomIn();
    void zoomOut();
    void zoomActualSize();
    void fitToWindow();

    QScrollArea* scrollArea() const noexcept;
    QLabel* zoomStatusLabel() const noexcept;

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    double computeFitZoomFactor() const;
    void updateRenderedImage();

    QImage m_image;
    QScrollArea* m_scrollArea = nullptr;
    QLabel* m_imageLabel = nullptr;
    QLabel* m_zoomStatusLabel = nullptr;
    QPushButton* m_zoomOutButton = nullptr;
    QPushButton* m_zoomInButton = nullptr;
    QPushButton* m_actualSizeButton = nullptr;
    QPushButton* m_fitButton = nullptr;
    double m_zoomFactor = 1.0;
    bool m_fitToWindow = false;
};

} // namespace ste
