#pragma once

#include "utils/Types.h"

#include <QByteArray>

class QImage;

namespace ste {

class ImagePipeline {
public:
    struct Options {
        int maxWidth = 1280;
        int lossyQuality = 80;      // range 78-82 with use_sharp_yuv = 1
        int smallThresholdPx = 600; // < 600px -> near-lossless/lossless
        int nearLosslessLevel = 60;
    };

    static Result<EncodedImage> processAndEncode(const QImage& input, const Options& opts);
    static Result<EncodedImage> processAndEncode(const QImage& input);
    static Result<QImage> decodeWebP(const QByteArray& webpBlob);
    static bool needsWhiteBackground(const QImage& rgbaImage);
    static QImage applyWhiteBackgroundIfNeeded(const QImage& image);
};

} // namespace ste
