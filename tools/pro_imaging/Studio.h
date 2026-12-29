// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "ProImage.h"

#include <QStringList>

namespace pro {

// A page number is zero based. Only TIFF accepts a nonzero page.
Error readStudio(const QString &path, const QString &suffix, bool decode, Image &out, int page = 0,
                 int *pages = nullptr);
Error writeStudio(const QString &path, const QString &suffix, const QImage &pixels);
Error writeStudioPages(const QString &path, const QString &suffix, const QStringList &pngs);
Error convertProfile(QImage &pixels, const QString &profile);
Error adjustHdr(QImage &pixels, double exposure, int toneMap);

} // namespace pro
