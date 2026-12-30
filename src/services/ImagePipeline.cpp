#include "services/ImagePipeline.h"

#include <QCryptographicHash>
#include <QImage>
#include <QPainter>

#include <webp/decode.h>
#include <webp/encode.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace ste {

namespace {

constexpr int kOpaqueAlpha = 255;
constexpr int kVisibleAlphaThreshold = 16;
constexpr double kDarkLuminanceThreshold = 100.0;

struct ScopedWebPPicture {
    WebPPicture pic{};
    bool initialized = false;

    ScopedWebPPicture() = default;
    ScopedWebPPicture(const ScopedWebPPicture&) = delete;
    ScopedWebPPicture& operator=(const ScopedWebPPicture&) = delete;
    ScopedWebPPicture(ScopedWebPPicture&&) = delete;
    ScopedWebPPicture& operator=(ScopedWebPPicture&&) = delete;

    bool init() {
        initialized = (WebPPictureInit(&pic) != 0);
        return initialized;
    }

    ~ScopedWebPPicture() {
        if (initialized) {
            WebPPictureFree(&pic);
        }
    }
};

struct ScopedWebPMemoryWriter {
    WebPMemoryWriter writer{};

    ScopedWebPMemoryWriter() { WebPMemoryWriterInit(&writer); }
    ScopedWebPMemoryWriter(const ScopedWebPMemoryWriter&) = delete;
    ScopedWebPMemoryWriter& operator=(const ScopedWebPMemoryWriter&) = delete;
    ScopedWebPMemoryWriter(ScopedWebPMemoryWriter&&) = delete;
    ScopedWebPMemoryWriter& operator=(ScopedWebPMemoryWriter&&) = delete;

    ~ScopedWebPMemoryWriter() { WebPMemoryWriterClear(&writer); }
};

QImage compositeOnWhite(const QImage& rgbaImage) {
    QImage composited(rgbaImage.size(), QImage::Format_RGBA8888);
    composited.fill(Qt::white);
    {
        QPainter painter(&composited);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        painter.drawImage(0, 0, rgbaImage);
    }
    return composited;
}

} // namespace

bool ImagePipeline::needsWhiteBackground(const QImage& rgbaImage) {
    if (rgbaImage.isNull() || rgbaImage.width() <= 0 || rgbaImage.height() <= 0) {
        return false;
    }

    if (!rgbaImage.hasAlphaChannel()) {
        return false;
    }

    const QImage rgba = (rgbaImage.format() == QImage::Format_RGBA8888)
                            ? rgbaImage
                            : rgbaImage.convertToFormat(QImage::Format_RGBA8888);
    if (rgba.isNull()) {
        return false;
    }

    std::size_t transparentPixels = 0;
    double weightedLuminanceSum = 0.0;
    double weightSum = 0.0;

    const int width = rgba.width();
    const int height = rgba.height();
    for (int y = 0; y < height; ++y) {
        const std::uint8_t* row = rgba.constScanLine(y);
        for (int x = 0; x < width; ++x) {
            const int offset = x * 4;
            const std::uint8_t r = row[offset];
            const std::uint8_t g = row[offset + 1];
            const std::uint8_t b = row[offset + 2];
            const std::uint8_t a = row[offset + 3];

            if (a < kOpaqueAlpha) {
                ++transparentPixels;
            }

            if (a >= kVisibleAlphaThreshold) {
                const double weight = static_cast<double>(a) / 255.0;
                const double luminance = (0.2126 * static_cast<double>(r)) +
                                         (0.7152 * static_cast<double>(g)) +
                                         (0.0722 * static_cast<double>(b));
                weightedLuminanceSum += luminance * weight;
                weightSum += weight;
            }
        }
    }

    if (transparentPixels == 0 || weightSum <= 0.0) {
        return false;
    }

    const double meanLuminance = weightedLuminanceSum / weightSum;
    return meanLuminance < kDarkLuminanceThreshold;
}

QImage ImagePipeline::applyWhiteBackgroundIfNeeded(const QImage& image) {
    if (image.isNull() || !image.hasAlphaChannel()) {
        return image;
    }
    const QImage rgba = (image.format() == QImage::Format_RGBA8888)
                            ? image
                            : image.convertToFormat(QImage::Format_RGBA8888);
    if (!needsWhiteBackground(rgba)) {
        return image;
    }
    return compositeOnWhite(rgba);
}

Result<EncodedImage> ImagePipeline::processAndEncode(const QImage& input) {
    return processAndEncode(input, Options{});
}

Result<EncodedImage> ImagePipeline::processAndEncode(const QImage& input, const Options& opts) {
    if (input.isNull() || input.width() <= 0 || input.height() <= 0) {
        return {std::nullopt, QStringLiteral("Cannot encode null or empty image")};
    }

    QImage working = input;
    if (opts.maxWidth > 0 && working.width() > opts.maxWidth) {
        working = working.scaledToWidth(opts.maxWidth, Qt::SmoothTransformation);
    }

    if (working.format() != QImage::Format_RGBA8888) {
        working = working.convertToFormat(QImage::Format_RGBA8888);
    }

    if (working.isNull() || working.width() <= 0 || working.height() <= 0) {
        return {std::nullopt, QStringLiteral("Failed to normalize image to RGBA8888")};
    }

    working = applyWhiteBackgroundIfNeeded(working);

    const qsizetype stride = working.bytesPerLine();
    if (stride <= 0 || stride > std::numeric_limits<int>::max()) {
        return {std::nullopt, QStringLiteral("Image stride exceeds libwebp limits")};
    }

    WebPConfig config{};
    const bool useNearLossless = (working.width() < opts.smallThresholdPx);
    if (useNearLossless) {
        if (WebPConfigInit(&config) == 0) {
            return {std::nullopt, QStringLiteral("Failed to initialize libwebp config")};
        }
        config.lossless = 1;
        config.near_lossless = std::clamp(opts.nearLosslessLevel, 0, 100);
        config.exact = 0;
    } else {
        const float quality = static_cast<float>(std::clamp(opts.lossyQuality, 0, 100));
        if (WebPConfigPreset(&config, WEBP_PRESET_DEFAULT, quality) == 0) {
            return {std::nullopt, QStringLiteral("Failed to initialize libwebp lossy preset")};
        }
        config.lossless = 0;
        config.use_sharp_yuv = 1;
    }

    if (WebPValidateConfig(&config) == 0) {
        return {std::nullopt, QStringLiteral("Invalid libwebp encoder configuration")};
    }

    ScopedWebPPicture scopedPic;
    if (!scopedPic.init()) {
        return {std::nullopt, QStringLiteral("Failed to initialize WebPPicture")};
    }

    scopedPic.pic.width = working.width();
    scopedPic.pic.height = working.height();
    scopedPic.pic.use_argb = 1;

    ScopedWebPMemoryWriter scopedWriter;
    scopedPic.pic.writer = WebPMemoryWrite;
    scopedPic.pic.custom_ptr = &scopedWriter.writer;

    if (WebPPictureImportRGBA(&scopedPic.pic, working.constBits(), static_cast<int>(stride)) == 0) {
        return {std::nullopt, QStringLiteral("Failed to import RGBA pixels into WebPPicture")};
    }

    if (WebPEncode(&config, &scopedPic.pic) == 0) {
        return {std::nullopt, QStringLiteral("libwebp encoding failed (error code %1)")
                                  .arg(static_cast<int>(scopedPic.pic.error_code))};
    }

    if (scopedWriter.writer.mem == nullptr || scopedWriter.writer.size == 0 ||
        scopedWriter.writer.size >
            static_cast<std::size_t>(std::numeric_limits<qsizetype>::max())) {
        return {std::nullopt, QStringLiteral("libwebp produced empty or oversized output")};
    }

    QByteArray webpBlob(reinterpret_cast<const char*>(scopedWriter.writer.mem),
                        static_cast<qsizetype>(scopedWriter.writer.size));
    QByteArray sha256 = QCryptographicHash::hash(webpBlob, QCryptographicHash::Sha256);

    EncodedImage encoded;
    encoded.webpBlob = std::move(webpBlob);
    encoded.sha256 = std::move(sha256);
    encoded.width = working.width();
    encoded.height = working.height();
    return {std::move(encoded), {}};
}

Result<QImage> ImagePipeline::decodeWebP(const QByteArray& webpBlob) {
    if (webpBlob.isEmpty()) {
        return {std::nullopt, QStringLiteral("Cannot decode empty WebP data")};
    }

    const auto* data = reinterpret_cast<const std::uint8_t*>(webpBlob.constData());
    const auto dataSize = static_cast<std::size_t>(webpBlob.size());

    int width = 0;
    int height = 0;
    if (WebPGetInfo(data, dataSize, &width, &height) == 0 || width <= 0 || height <= 0) {
        return {std::nullopt, QStringLiteral("Invalid or corrupt WebP header")};
    }

    QImage image(width, height, QImage::Format_RGBA8888);
    if (image.isNull()) {
        return {std::nullopt, QStringLiteral("Failed to allocate QImage for WebP decode")};
    }

    const qsizetype stride = image.bytesPerLine();
    const qsizetype bufferSize = image.sizeInBytes();
    if (stride <= 0 || stride > std::numeric_limits<int>::max() || bufferSize <= 0) {
        return {std::nullopt, QStringLiteral("Decoded image dimensions exceed buffer limits")};
    }

    std::uint8_t* decoded =
        WebPDecodeRGBAInto(data, dataSize, image.bits(), static_cast<std::size_t>(bufferSize),
                           static_cast<int>(stride));
    if (decoded == nullptr) {
        return {std::nullopt, QStringLiteral("Failed to decode WebP image data")};
    }

    return {std::move(image), {}};
}

} // namespace ste
