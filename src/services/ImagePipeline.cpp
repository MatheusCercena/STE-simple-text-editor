#include "services/ImagePipeline.h"

#include <QCryptographicHash>
#include <QImage>
#include <QPainter>

#include <webp/decode.h>
#include <webp/encode.h>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace ste {

namespace {

constexpr int kVisibleAlphaThreshold = 16;
constexpr std::uint64_t kRec709RedWeight = 2126ULL;
constexpr std::uint64_t kRec709GreenWeight = 7152ULL;
constexpr std::uint64_t kRec709BlueWeight = 722ULL;
constexpr std::uint64_t kDarkLuminanceThresholdScaled = 100ULL * 10000ULL;

constexpr std::uint32_t kArgb32AlphaMask = 0xFF000000U;
constexpr std::uint32_t kRgba8888AlphaMask =
    (std::endian::native == std::endian::little) ? 0xFF000000U : 0x000000FFU;

bool hasAnyTransparentPixel32(const QImage& image, std::uint32_t alphaMask) {
    const int width = image.width();
    const int height = image.height();
    for (int y = 0; y < height; ++y) {
        const auto* row = reinterpret_cast<const std::uint32_t*>(image.constScanLine(y));
        std::uint32_t alphaAnd = alphaMask;
        for (int x = 0; x < width; ++x) {
            alphaAnd &= row[x];
        }
        if ((alphaAnd & alphaMask) != alphaMask) {
            return true;
        }
    }
    return false;
}

template <typename ReadPixelFn>
bool isDarkMeanLuminance(const QImage& image, ReadPixelFn&& readPixel) {
    const int width = image.width();
    const int height = image.height();

    std::uint64_t weightedLum10kSum = 0;
    std::uint64_t alphaSum = 0;

    for (int y = 0; y < height; ++y) {
        const std::uint8_t* row = image.constScanLine(y);
        for (int x = 0; x < width; ++x) {
            std::uint8_t r = 0;
            std::uint8_t g = 0;
            std::uint8_t b = 0;
            std::uint8_t a = 0;
            readPixel(row, x, r, g, b, a);

            if (a >= kVisibleAlphaThreshold) {
                const std::uint64_t lum10k =
                    (kRec709RedWeight * r) + (kRec709GreenWeight * g) + (kRec709BlueWeight * b);
                weightedLum10kSum += lum10k * a;
                alphaSum += a;
            }
        }
    }

    return alphaSum > 0 && weightedLum10kSum < (kDarkLuminanceThresholdScaled * alphaSum);
}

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
    // Format_RGBX8888 has no alpha channel, so WebPPictureImportRGBX omits the alpha plane
    // during encode and decodeWebP() decodes the result directly into 3-byte Format_RGB888.
    QImage composited(rgbaImage.size(), QImage::Format_RGBX8888);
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

    switch (rgbaImage.format()) {
    case QImage::Format_RGBA8888:
        if (!hasAnyTransparentPixel32(rgbaImage, kRgba8888AlphaMask)) {
            return false;
        }
        return isDarkMeanLuminance(rgbaImage,
                                   [](const std::uint8_t* row, int x, std::uint8_t& r,
                                      std::uint8_t& g, std::uint8_t& b, std::uint8_t& a) {
                                       const int offset = x * 4;
                                       r = row[offset];
                                       g = row[offset + 1];
                                       b = row[offset + 2];
                                       a = row[offset + 3];
                                   });

    case QImage::Format_RGBA8888_Premultiplied:
        if (!hasAnyTransparentPixel32(rgbaImage, kRgba8888AlphaMask)) {
            return false;
        }
        return isDarkMeanLuminance(rgbaImage, [](const std::uint8_t* row, int x, std::uint8_t& r,
                                                 std::uint8_t& g, std::uint8_t& b,
                                                 std::uint8_t& a) {
            const int offset = x * 4;
            a = row[offset + 3];
            if (a < kVisibleAlphaThreshold) {
                return;
            }
            if (a == 255) {
                r = row[offset];
                g = row[offset + 1];
                b = row[offset + 2];
            } else {
                const QRgb straight =
                    qUnpremultiply(qRgba(row[offset], row[offset + 1], row[offset + 2], a));
                r = static_cast<std::uint8_t>(qRed(straight));
                g = static_cast<std::uint8_t>(qGreen(straight));
                b = static_cast<std::uint8_t>(qBlue(straight));
            }
        });

    case QImage::Format_ARGB32:
        if (!hasAnyTransparentPixel32(rgbaImage, kArgb32AlphaMask)) {
            return false;
        }
        return isDarkMeanLuminance(rgbaImage,
                                   [](const std::uint8_t* row, int x, std::uint8_t& r,
                                      std::uint8_t& g, std::uint8_t& b, std::uint8_t& a) {
                                       const QRgb px = reinterpret_cast<const QRgb*>(row)[x];
                                       a = static_cast<std::uint8_t>(qAlpha(px));
                                       if (a < kVisibleAlphaThreshold) {
                                           return;
                                       }
                                       r = static_cast<std::uint8_t>(qRed(px));
                                       g = static_cast<std::uint8_t>(qGreen(px));
                                       b = static_cast<std::uint8_t>(qBlue(px));
                                   });

    case QImage::Format_ARGB32_Premultiplied:
        if (!hasAnyTransparentPixel32(rgbaImage, kArgb32AlphaMask)) {
            return false;
        }
        return isDarkMeanLuminance(rgbaImage,
                                   [](const std::uint8_t* row, int x, std::uint8_t& r,
                                      std::uint8_t& g, std::uint8_t& b, std::uint8_t& a) {
                                       const QRgb px = reinterpret_cast<const QRgb*>(row)[x];
                                       a = static_cast<std::uint8_t>(qAlpha(px));
                                       if (a < kVisibleAlphaThreshold) {
                                           return;
                                       }
                                       const QRgb straight = (a == 255) ? px : qUnpremultiply(px);
                                       r = static_cast<std::uint8_t>(qRed(straight));
                                       g = static_cast<std::uint8_t>(qGreen(straight));
                                       b = static_cast<std::uint8_t>(qBlue(straight));
                                   });

    default: {
        const QImage rgba = rgbaImage.convertToFormat(QImage::Format_RGBA8888);
        if (rgba.isNull()) {
            return false;
        }
        return needsWhiteBackground(rgba);
    }
    }
}

QImage ImagePipeline::applyWhiteBackgroundIfNeeded(const QImage& image) {
    if (image.isNull() || !image.hasAlphaChannel()) {
        return image;
    }
    if (!needsWhiteBackground(image)) {
        return image;
    }
    return compositeOnWhite(image);
}

Result<EncodedImage> ImagePipeline::processAndEncode(const QImage& input) {
    return processAndEncode(input, Options{});
}

Result<EncodedImage> ImagePipeline::processAndEncode(const QImage& input, const Options& opts) {
    if (input.isNull() || input.width() <= 0 || input.height() <= 0) {
        return {std::nullopt, QStringLiteral("Cannot encode null or empty image")};
    }

    QImage working = input;
    const bool exceedsWidth = (opts.maxWidth > 0 && working.width() > opts.maxWidth);
    const bool exceedsHeight = (opts.maxHeight > 0 && working.height() > opts.maxHeight);
    if (exceedsWidth || exceedsHeight) {
        const int capW = (opts.maxWidth > 0) ? opts.maxWidth : working.width();
        const int capH = (opts.maxHeight > 0) ? opts.maxHeight : working.height();
        working = working.scaled(capW, capH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    working = applyWhiteBackgroundIfNeeded(working);

    if (working.isNull() || working.width() <= 0 || working.height() <= 0) {
        return {std::nullopt, QStringLiteral("Failed to normalize image before encoding")};
    }

    const int outWidth = working.width();
    const int outHeight = working.height();

    WebPConfig config{};
    const bool useNearLossless = (opts.smallThresholdPx > 0 && outWidth < opts.smallThresholdPx);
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
        config.use_sharp_yuv = opts.useSharpYuv ? 1 : 0;
    }

    if (WebPValidateConfig(&config) == 0) {
        return {std::nullopt, QStringLiteral("Invalid libwebp encoder configuration")};
    }

    ScopedWebPPicture scopedPic;
    if (!scopedPic.init()) {
        return {std::nullopt, QStringLiteral("Failed to initialize WebPPicture")};
    }

    scopedPic.pic.width = outWidth;
    scopedPic.pic.height = outHeight;
    // Lossy mode without sharp_yuv encodes directly from YUV420 without keeping an extra ARGB
    // plane.
    scopedPic.pic.use_argb = (useNearLossless || opts.useSharpYuv) ? 1 : 0;

    ScopedWebPMemoryWriter scopedWriter;
    scopedPic.pic.writer = WebPMemoryWrite;
    scopedPic.pic.custom_ptr = &scopedWriter.writer;

    // Import pixels directly from native QImage layouts when possible to avoid a redundant
    // full-frame Format_RGBA8888 copy before WebPPictureImport*.
    auto importDirect = [&](const QImage& src) -> int {
        const qsizetype stride = src.bytesPerLine();
        if (stride <= 0 || stride > std::numeric_limits<int>::max()) {
            return 0;
        }
        const int intStride = static_cast<int>(stride);
        switch (src.format()) {
        case QImage::Format_RGBA8888:
            return WebPPictureImportRGBA(&scopedPic.pic, src.constBits(), intStride);
        case QImage::Format_RGBX8888:
            return WebPPictureImportRGBX(&scopedPic.pic, src.constBits(), intStride);
        case QImage::Format_RGB888:
            return WebPPictureImportRGB(&scopedPic.pic, src.constBits(), intStride);
        case QImage::Format_ARGB32:
            if constexpr (std::endian::native == std::endian::little) {
                return WebPPictureImportBGRA(&scopedPic.pic, src.constBits(), intStride);
            }
            return -1;
        case QImage::Format_RGB32:
            if constexpr (std::endian::native == std::endian::little) {
                return WebPPictureImportBGRX(&scopedPic.pic, src.constBits(), intStride);
            }
            return -1;
        default:
            return -1;
        }
    };

    int importRc = importDirect(working);
    if (importRc < 0) {
        working = working.convertToFormat(QImage::Format_RGBA8888);
        if (working.isNull()) {
            return {std::nullopt, QStringLiteral("Failed to normalize image to RGBA8888")};
        }
        importRc = importDirect(working);
    }
    if (importRc == 0) {
        return {std::nullopt, QStringLiteral("Failed to import pixels into WebPPicture")};
    }

    // Release the working QImage pixel buffer before WebPEncode allocates internal encoder buffers.
    working = QImage{};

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
    encoded.width = outWidth;
    encoded.height = outHeight;
    return {std::move(encoded), {}};
}

Result<QImage> ImagePipeline::decodeWebP(const QByteArray& webpBlob) {
    return decodeWebP(webpBlob, QSize{});
}

Result<QImage> ImagePipeline::decodeWebP(const QByteArray& webpBlob, const QSize& targetSize) {
    if (webpBlob.isEmpty()) {
        return {std::nullopt, QStringLiteral("Cannot decode empty WebP data")};
    }

    const auto* data = reinterpret_cast<const std::uint8_t*>(webpBlob.constData());
    const auto dataSize = static_cast<std::size_t>(webpBlob.size());

    WebPBitstreamFeatures features{};
    if (WebPGetFeatures(data, dataSize, &features) != VP8_STATUS_OK || features.width <= 0 ||
        features.height <= 0) {
        return {std::nullopt, QStringLiteral("Invalid or corrupt WebP header")};
    }

    const int srcWidth = features.width;
    const int srcHeight = features.height;
    const bool hasAlpha = (features.has_alpha != 0);

    int decodeWidth = srcWidth;
    int decodeHeight = srcHeight;
    bool useScaling = false;
    if (targetSize.isValid() && targetSize.width() > 0 && targetSize.height() > 0 &&
        (targetSize.width() < srcWidth || targetSize.height() < srcHeight)) {
        decodeWidth = std::clamp(targetSize.width(), 1, srcWidth);
        decodeHeight = std::clamp(targetSize.height(), 1, srcHeight);
        useScaling = (decodeWidth < srcWidth || decodeHeight < srcHeight);
    }

    // Decode opaque WebP images directly into 24-bit Format_RGB888 (3 bytes/px) to save 25% RAM
    // in NoteDocument::m_decodedImages compared to Format_RGBA8888 (4 bytes/px).
    const QImage::Format decodeFormat = hasAlpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888;
    QImage image(decodeWidth, decodeHeight, decodeFormat);
    if (image.isNull()) {
        return {std::nullopt, QStringLiteral("Failed to allocate QImage for WebP decode")};
    }

    const qsizetype stride = image.bytesPerLine();
    const qsizetype bufferSize = image.sizeInBytes();
    if (stride <= 0 || stride > std::numeric_limits<int>::max() || bufferSize <= 0) {
        return {std::nullopt, QStringLiteral("Decoded image dimensions exceed buffer limits")};
    }

    if (useScaling) {
        WebPDecoderConfig config{};
        if (WebPInitDecoderConfig(&config) == 0) {
            return {std::nullopt, QStringLiteral("Failed to initialize WebP decoder config")};
        }
        config.options.use_scaling = 1;
        config.options.scaled_width = decodeWidth;
        config.options.scaled_height = decodeHeight;
        config.output.colorspace = hasAlpha ? MODE_RGBA : MODE_RGB;
        config.output.is_external_memory = 1;
        config.output.u.RGBA.rgba = image.bits();
        config.output.u.RGBA.size = static_cast<std::size_t>(bufferSize);
        config.output.u.RGBA.stride = static_cast<int>(stride);

        const VP8StatusCode status = WebPDecode(data, dataSize, &config);
        WebPFreeDecBuffer(&config.output);
        if (status != VP8_STATUS_OK) {
            return {std::nullopt, QStringLiteral("Failed to decode scaled WebP image data")};
        }
        return {std::move(image), {}};
    }

    std::uint8_t* decoded =
        hasAlpha
            ? WebPDecodeRGBAInto(data, dataSize, image.bits(), static_cast<std::size_t>(bufferSize),
                                 static_cast<int>(stride))
            : WebPDecodeRGBInto(data, dataSize, image.bits(), static_cast<std::size_t>(bufferSize),
                                static_cast<int>(stride));
    if (decoded == nullptr) {
        return {std::nullopt, QStringLiteral("Failed to decode WebP image data")};
    }

    return {std::move(image), {}};
}

} // namespace ste
