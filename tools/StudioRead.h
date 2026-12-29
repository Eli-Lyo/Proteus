// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include <QFile>

namespace engineer::studio {
enum class ReadStatus { Ok, Failed, TooLarge };

// The caller opens a regular file at offset zero. QFile allocates for the
// requested length, so reserve only one extra byte to catch concurrent growth.
inline ReadStatus readFile(QFile &file, qint64 limit, QByteArray &bytes)
{
    const auto size = file.size();
    if (size < 0)
        return ReadStatus::Failed;
    if (size > limit)
        return ReadStatus::TooLarge;
    bytes = file.read(size + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() != size || file.size() != size)
        return ReadStatus::Failed;
    return ReadStatus::Ok;
}
} // namespace engineer::studio
