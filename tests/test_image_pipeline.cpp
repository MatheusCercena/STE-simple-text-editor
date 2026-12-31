#include "services/ImagePipeline.h"

#include <QColor>
#include <QImage>
#include <QPainter>
#include <QtTest/QtTest>

namespace {

QImage makeSolidImage(int width, int height, const QColor& color,
                      QImage::Format format = QImage::Format_RGBA8888) {
    QImage img(width, height, format);
    img.fill(color);
    return img;
}

QImage makeGradientPhoto(int width, int height) {
    QImage img(width, height, QImage::Format_RGBA8888);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int r = (x * 255) / std::max(1, width - 1);
            const int g = (y * 255) / std::max(1, height - 1);
            const int b = ((x + y) * 127) / std::max(1, width + height - 2);
            img.setPixelColor(x, y, QColor(r, g, b, 255));
        }
    }
    return img;
}

QImage makeTransparentDiagram(int width, int height, const QColor& strokeColor) {
    QImage img(width, height, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);
    QPainter painter(&img);
    painter.setPen(Qt::NoPen);
    painter.setBrush(strokeColor);
    painter.drawRect(width / 4, height / 4, width / 2, height / 2);
    return img;
}

} // namespace

class TestImagePipeline : public QObject {
    Q_OBJECT

private slots:
    void rejectsNullAndEmptyImage() {
        const auto nullRes = ste::ImagePipeline::processAndEncode(QImage{});
        QVERIFY(!nullRes.ok());
        QVERIFY(!nullRes.error.isEmpty());

        const auto zeroRes =
            ste::ImagePipeline::processAndEncode(QImage(0, 0, QImage::Format_RGBA8888));
        QVERIFY(!zeroRes.ok());
        QVERIFY(!zeroRes.error.isEmpty());
    }

    void rejectsEmptyAndCorruptWebPDecode() {
        const auto emptyRes = ste::ImagePipeline::decodeWebP(QByteArray{});
        QVERIFY(!emptyRes.ok());
        QVERIFY(!emptyRes.error.isEmpty());

        const auto corruptRes =
            ste::ImagePipeline::decodeWebP(QByteArray("not a valid webp payload"));
        QVERIFY(!corruptRes.ok());
        QVERIFY(!corruptRes.error.isEmpty());

        // Truncated RIFF/WEBP header should also fail cleanly.
        const auto truncatedRes =
            ste::ImagePipeline::decodeWebP(QByteArray("RIFF\x10\x00\x00\x00WEBP", 12));
        QVERIFY(!truncatedRes.ok());
        QVERIFY(!truncatedRes.error.isEmpty());
    }

    void downscalesLargeImagesAndNeverUpscales() {
        const QImage wide = makeGradientPhoto(2560, 1280);
        const auto wideRes = ste::ImagePipeline::processAndEncode(wide);
        QVERIFY2(wideRes.ok(), qPrintable(wideRes.error));
        QCOMPARE(wideRes.value->width, 960);
        QCOMPARE(wideRes.value->height, 480);
        QCOMPARE(wideRes.value->sha256.size(), 32);

        const auto decodedWide = ste::ImagePipeline::decodeWebP(wideRes.value->webpBlob);
        QVERIFY2(decodedWide.ok(), qPrintable(decodedWide.error));
        QCOMPARE(decodedWide.value->width(), 960);
        QCOMPARE(decodedWide.value->height(), 480);
        QCOMPARE(decodedWide.value->format(), QImage::Format_RGB888);

        // Tall image exceeding 540px height must also downscale within 960x540 keeping aspect.
        const QImage tall = makeGradientPhoto(800, 1080);
        const auto tallRes = ste::ImagePipeline::processAndEncode(tall);
        QVERIFY2(tallRes.ok(), qPrintable(tallRes.error));
        QCOMPARE(tallRes.value->width, 400);
        QCOMPARE(tallRes.value->height, 540);

        // Display-scaled decode must scale down without upscaling, preserving RGB888 for opaque.
        const auto decodedScaled =
            ste::ImagePipeline::decodeWebP(wideRes.value->webpBlob, QSize(320, 160));
        QVERIFY2(decodedScaled.ok(), qPrintable(decodedScaled.error));
        QCOMPARE(decodedScaled.value->size(), QSize(320, 160));
        QCOMPARE(decodedScaled.value->format(), QImage::Format_RGB888);
        const auto decodedNoUpscale =
            ste::ImagePipeline::decodeWebP(wideRes.value->webpBlob, QSize(1600, 800));
        QVERIFY2(decodedNoUpscale.ok(), qPrintable(decodedNoUpscale.error));
        QCOMPARE(decodedNoUpscale.value->size(), QSize(960, 480));

        const QImage small = makeGradientPhoto(400, 300);
        const auto smallRes = ste::ImagePipeline::processAndEncode(small);
        QVERIFY2(smallRes.ok(), qPrintable(smallRes.error));
        QCOMPARE(smallRes.value->width, 400);
        QCOMPARE(smallRes.value->height, 300);
    }

    void needsWhiteBackgroundHeuristic() {
        const QImage opaqueDark = makeSolidImage(64, 64, QColor(10, 10, 10, 255));
        QVERIFY(!ste::ImagePipeline::needsWhiteBackground(opaqueDark));

        const QImage opaqueRgb = makeSolidImage(64, 64, QColor(10, 10, 10), QImage::Format_RGB32);
        QVERIFY(!ste::ImagePipeline::needsWhiteBackground(opaqueRgb));

        const QImage fullyTransparent = makeSolidImage(64, 64, QColor(0, 0, 0, 0));
        QVERIFY(!ste::ImagePipeline::needsWhiteBackground(fullyTransparent));

        const QImage lightTransparent = makeTransparentDiagram(64, 64, QColor(235, 235, 235, 255));
        QVERIFY(!ste::ImagePipeline::needsWhiteBackground(lightTransparent));

        const QImage darkTransparent = makeTransparentDiagram(64, 64, QColor(20, 20, 20, 255));
        QVERIFY(ste::ImagePipeline::needsWhiteBackground(darkTransparent));

        // Verify parity across all fast-path 32-bit alpha formats and Indexed8 fallback.
        const QImage::Format alphaFormats[] = {
            QImage::Format_RGBA8888,
            QImage::Format_RGBA8888_Premultiplied,
            QImage::Format_ARGB32,
            QImage::Format_ARGB32_Premultiplied,
        };
        for (const QImage::Format fmt : alphaFormats) {
            QVERIFY(ste::ImagePipeline::needsWhiteBackground(darkTransparent.convertToFormat(fmt)));
            QVERIFY(
                !ste::ImagePipeline::needsWhiteBackground(lightTransparent.convertToFormat(fmt)));
            QVERIFY(!ste::ImagePipeline::needsWhiteBackground(opaqueDark.convertToFormat(fmt)));
            QVERIFY(
                !ste::ImagePipeline::needsWhiteBackground(fullyTransparent.convertToFormat(fmt)));
        }

        // Semi-transparent alpha threshold boundary (a == 15 ignored, a == 16 counted).
        const QImage belowAlphaThreshold = makeTransparentDiagram(32, 32, QColor(10, 10, 10, 15));
        QVERIFY(!ste::ImagePipeline::needsWhiteBackground(belowAlphaThreshold));
        const QImage atAlphaThreshold = makeTransparentDiagram(32, 32, QColor(10, 10, 10, 16));
        QVERIFY(ste::ImagePipeline::needsWhiteBackground(atAlphaThreshold));
        QVERIFY(ste::ImagePipeline::needsWhiteBackground(
            atAlphaThreshold.convertToFormat(QImage::Format_ARGB32_Premultiplied)));
        QVERIFY(ste::ImagePipeline::needsWhiteBackground(
            atAlphaThreshold.convertToFormat(QImage::Format_RGBA8888_Premultiplied)));

        // Luminance threshold boundary (99 < 100 -> true; 101 >= 100 -> false).
        const QImage darkBoundary = makeTransparentDiagram(32, 32, QColor(99, 99, 99, 200));
        const QImage lightBoundary = makeTransparentDiagram(32, 32, QColor(101, 101, 101, 200));
        QVERIFY(ste::ImagePipeline::needsWhiteBackground(darkBoundary));
        QVERIFY(!ste::ImagePipeline::needsWhiteBackground(lightBoundary));

        // Indexed8 fallback with transparent color-table entry.
        QImage indexedDark(32, 32, QImage::Format_Indexed8);
        indexedDark.setColorCount(2);
        indexedDark.setColor(0, qRgba(0, 0, 0, 0));
        indexedDark.setColor(1, qRgba(20, 20, 20, 255));
        indexedDark.fill(0);
        for (int y = 8; y < 24; ++y) {
            std::uint8_t* row = indexedDark.scanLine(y);
            for (int x = 8; x < 24; ++x) {
                row[x] = 1;
            }
        }
        QVERIFY(ste::ImagePipeline::needsWhiteBackground(indexedDark));
    }

    void darkTransparentImageEncodesWithWhiteBackground() {
        const QImage darkDiagram = makeTransparentDiagram(120, 120, QColor(15, 15, 15, 255));
        const auto encoded = ste::ImagePipeline::processAndEncode(darkDiagram);
        QVERIFY2(encoded.ok(), qPrintable(encoded.error));

        const auto decoded = ste::ImagePipeline::decodeWebP(encoded.value->webpBlob);
        QVERIFY2(decoded.ok(), qPrintable(decoded.error));
        QCOMPARE(decoded.value->format(), QImage::Format_RGB888);

        // Corner was originally transparent; after compositing it must be opaque white.
        const QColor corner = decoded.value->pixelColor(2, 2);
        QCOMPARE(corner.alpha(), 255);
        QVERIFY(corner.red() >= 245);
        QVERIFY(corner.green() >= 245);
        QVERIFY(corner.blue() >= 245);

        // Center was originally dark foreground; it must remain dark.
        const QColor center = decoded.value->pixelColor(60, 60);
        QCOMPARE(center.alpha(), 255);
        QVERIFY(center.red() <= 35);
        QVERIFY(center.green() <= 35);
        QVERIFY(center.blue() <= 35);
    }

    void lightTransparentImagePreservesTransparency() {
        const QImage lightDiagram = makeTransparentDiagram(120, 120, QColor(240, 240, 240, 255));
        const auto encoded = ste::ImagePipeline::processAndEncode(lightDiagram);
        QVERIFY2(encoded.ok(), qPrintable(encoded.error));

        const auto decoded = ste::ImagePipeline::decodeWebP(encoded.value->webpBlob);
        QVERIFY2(decoded.ok(), qPrintable(decoded.error));
        QCOMPARE(decoded.value->format(), QImage::Format_RGBA8888);

        const auto decodedScaled =
            ste::ImagePipeline::decodeWebP(encoded.value->webpBlob, QSize(60, 60));
        QVERIFY2(decodedScaled.ok(), qPrintable(decodedScaled.error));
        QCOMPARE(decodedScaled.value->format(), QImage::Format_RGBA8888);

        const QColor corner = decoded.value->pixelColor(2, 2);
        QCOMPARE(corner.alpha(), 0);
    }

    void adaptiveEncodingPathsAndSha256Determinism() {
        // Small image (< 600px) now also receives unified lossy WebP optimization (NFR-10),
        // producing a compact lossy BLOB (much smaller than raw RGBA / near-lossless).
        const QImage smallImg = makeGradientPhoto(200, 150);
        const auto smallA = ste::ImagePipeline::processAndEncode(smallImg);
        const auto smallB = ste::ImagePipeline::processAndEncode(smallImg);
        QVERIFY2(smallA.ok(), qPrintable(smallA.error));
        QVERIFY2(smallB.ok(), qPrintable(smallB.error));
        QVERIFY(!smallA.value->webpBlob.isEmpty());
        QCOMPARE(smallA.value->sha256.size(), 32);
        QCOMPARE(smallA.value->sha256, smallB.value->sha256);
        QCOMPARE(smallA.value->webpBlob, smallB.value->webpBlob);

        ste::ImagePipeline::Options nearLosslessOpts;
        nearLosslessOpts.smallThresholdPx = 600;
        const auto smallNearLossless =
            ste::ImagePipeline::processAndEncode(smallImg, nearLosslessOpts);
        QVERIFY2(smallNearLossless.ok(), qPrintable(smallNearLossless.error));
        QVERIFY(smallA.value->webpBlob.size() < smallNearLossless.value->webpBlob.size());

        const auto decodedSmall = ste::ImagePipeline::decodeWebP(smallA.value->webpBlob);
        QVERIFY2(decodedSmall.ok(), qPrintable(decodedSmall.error));
        QCOMPARE(decodedSmall.value->size(), QSize(200, 150));

        // Direct native-format import parity (ARGB32 / RGB32 / RGB888 without RGBA8888 copy).
        const QImage argb32 = smallImg.convertToFormat(QImage::Format_ARGB32);
        const auto argbRes = ste::ImagePipeline::processAndEncode(argb32);
        QVERIFY2(argbRes.ok(), qPrintable(argbRes.error));
        QCOMPARE(argbRes.value->sha256, smallA.value->sha256);

        // Large image within 960x540 cap.
        const QImage largeImg = makeGradientPhoto(800, 500);
        const auto largeA = ste::ImagePipeline::processAndEncode(largeImg);
        const auto largeB = ste::ImagePipeline::processAndEncode(largeImg);
        QVERIFY2(largeA.ok(), qPrintable(largeA.error));
        QVERIFY2(largeB.ok(), qPrintable(largeB.error));
        QVERIFY(!largeA.value->webpBlob.isEmpty());
        QCOMPARE(largeA.value->sha256.size(), 32);
        QCOMPARE(largeA.value->sha256, largeB.value->sha256);
        QVERIFY(largeA.value->sha256 != smallA.value->sha256);

        const auto decodedLarge = ste::ImagePipeline::decodeWebP(largeA.value->webpBlob);
        QVERIFY2(decodedLarge.ok(), qPrintable(decodedLarge.error));
        QCOMPARE(decodedLarge.value->size(), QSize(800, 500));
    }
};

QTEST_GUILESS_MAIN(TestImagePipeline)
#include "test_image_pipeline.moc"
