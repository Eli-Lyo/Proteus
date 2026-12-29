// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/FileSource.h"

#include <QList>

#include <atomic>

class QImage;
class QIODevice;

namespace engineer {

QList<FileFormat> imageTargets();
bool encodeImage(QIODevice &device, const QImage &pixels, FileFormat target);
bool encodeImageCancelable(QIODevice &device, const QImage &pixels, FileFormat target,
                           const std::atomic_bool &stop,
                           decltype(&encodeImage) encoder = encodeImage);
bool validateImage(const QString &path, FileFormat target, QSize expected);

} // namespace engineer
