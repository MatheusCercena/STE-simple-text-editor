#pragma once

#include "utils/Types.h"

#include <QTextDocument>
#include <QUrl>
#include <QVariant>

#include <cstddef>

class QImage;

namespace ste {

class NoteDocument : public QTextDocument {
    Q_OBJECT

public:
    explicit NoteDocument(QObject* parent = nullptr);

    void setImageCacheLimitBytes(std::size_t bytes);
    void clearImageCache();
    void registerDecodedImage(ImageId id, const QImage& image);
    void registerPendingImage(int tempToken, const QImage& image);

signals:
    void imageRequested(ImageId id);

protected:
    // Strictly accepts db://img/... ; returns exact-size placeholder if not yet decoded.
    QVariant loadResource(int type, const QUrl& name) override;
};

} // namespace ste
