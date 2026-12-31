#pragma once

#include "utils/Types.h"

#include <QByteArray>
#include <QSize>

class QImage;

namespace ste {

class ImagePipeline {
public:
    struct Options {
        int maxWidth = 960;
        int maxHeight = 540;
        int lossyQuality = 80;    // applied uniformly to all image sizes
        int smallThresholdPx = 0; // 0 = optimize all sizes with lossy WebP (NFR-10)
        int nearLosslessLevel = 60;
        bool useSharpYuv = false; // A/B verified: -2 MB peak, -46% latency, smaller BLOBs
    };

    static Result<EncodedImage> processAndEncode(const QImage& input, const Options& opts);
    static Result<EncodedImage> processAndEncode(const QImage& input);
    static Result<QImage> decodeWebP(const QByteArray& webpBlob);
    static Result<QImage> decodeWebP(const QByteArray& webpBlob, const QSize& targetSize);
    static bool needsWhiteBackground(const QImage& rgbaImage);
    static QImage applyWhiteBackgroundIfNeeded(const QImage& image);
};

} // namespace ste
