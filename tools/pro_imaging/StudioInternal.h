// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "Studio.h"
#include <QColorSpace>
#include <QFile>

namespace pro::studio {

inline bool big(const QString &suffix)
{
    return suffix == u"btf" || suffix == u"tf8";
}
inline bool tiff(const QString &suffix)
{
    return big(suffix) || suffix == u"tif" || suffix == u"tiff";
}
inline bool validSize(qint64 width, qint64 height)
{
    return width > 0 && height > 0 && width <= maxPixels / height;
}
Error readTiff(QFile &file, bool requireBig, bool decode, Image &image, int page, int *pages);
Error writeTiff(QFile &file, bool big, const QImage &pixels, const QStringList &pngs);
Error readJp2(QFile &file, bool raw, bool decode, Image &out);
Error saveJp2(QFile &file, bool raw, const QImage &pixels);
Error readHdr(QFile &file, bool decode, Image &out);
Error saveHdr(QFile &file, const QImage &pixels);
Error readExr(QFile &file, bool decode, Image &out);
Error saveExr(QFile &file, const QImage &pixels);
Error readPfm(QFile &file, bool decode, Image &out);
Error savePfm(QFile &file, const QImage &pixels);
QImage converted(const QImage &pixels, const QColorSpace &space, bool floating);
bool sameImage(const QImage &expected, const QImage &received);

} // namespace pro::studio
