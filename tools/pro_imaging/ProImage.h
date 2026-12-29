// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "ProProtocol.h"

#include <QImage>
#include <QSize>
#include <QString>

namespace pro {

struct Image {
    QSize size;
    bool alpha = false;
    int bits = 0;
    QImage pixels;
    bool dngExport = false;
};

inline constexpr qint64 maxPixels = 67108864;
inline constexpr qint64 maxBytes = 512LL * 1024 * 1024;

Error readRaw(const QString &path, const QString &suffix, bool decode, Image &out,
              const QString &dngDestination = {}, QSize expected = {});
Error readLayers(const QString &path, const QString &suffix, bool decode, Image &out);
Error readPrecision(const QString &path, const QString &suffix, bool decode, Image &out);
Error writePrecision(const QString &path, const QString &suffix, const QImage &pixels);

} // namespace pro
