#pragma once

#include <QDialog>
#include <QImage>
#include <QRect>

class QComboBox;
class QLabel;
class QPushButton;
class QWidget;

namespace ste {

enum class CropAspectPreset {
    Free,
    Original,
    Square1x1,
    Standard4x3,
    Wide16x9,
};

// Pure Qt Widgets + QPainter modal dialog for image cropping and aspect-ratio adjustment (FR-22).
class ImageCropDialog : public QDialog {
    Q_OBJECT

public:
    static constexpr int kMinCropSizePx = 16;

    explicit ImageCropDialog(const QImage& sourceImage, QWidget* parent = nullptr);

    QRect cropRect() const noexcept;
    QImage croppedImage() const;

    CropAspectPreset aspectPreset() const noexcept;
    void setAspectPreset(CropAspectPreset preset);
    void setCropRect(const QRect& rect);
    void resetCrop();

    QComboBox* aspectComboBox() const noexcept;
    QWidget* canvasWidget() const noexcept;

private:
    class CropCanvas;

    void updateDimensionsLabel();
    double aspectRatioForPreset(CropAspectPreset preset) const noexcept;

    QImage m_sourceImage;
    CropCanvas* m_canvas = nullptr;
    QComboBox* m_aspectCombo = nullptr;
    QLabel* m_dimensionsLabel = nullptr;
    QPushButton* m_resetButton = nullptr;
    QPushButton* m_cancelButton = nullptr;
    QPushButton* m_applyButton = nullptr;
    CropAspectPreset m_aspectPreset = CropAspectPreset::Free;
};

} // namespace ste
