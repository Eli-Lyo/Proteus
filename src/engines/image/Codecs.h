// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/FileSource.h"

class QFile;
class QImage;

namespace engineer {

constexpr qint64 kMaxPixels = 64LL * 1024 * 1024;
constexpr qint64 kMaxEncodedBytes = 512LL * 1024 * 1024;

inline ImportIssue checkDimensions(QSize size)
{
    if (size.isEmpty())
        return ImportIssue::Corrupt;
    if (qint64(size.width()) * size.height() > kMaxPixels)
        return ImportIssue::TooLarge;
    return ImportIssue::None;
}

ImportIssue readHeif(QFile &file, FileSource &source, QImage *pixels);
ImportIssue readJpegXL(QFile &file, FileSource &source, QImage *pixels);

} // namespace engineer
