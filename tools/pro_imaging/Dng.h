// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "ProImage.h"
#include <QByteArray>
#include <libraw/libraw.h>

namespace pro {

// An opened source is enough for the conservative import-time capability check.
bool supportsDng(LibRaw &raw);
// Both steps use the same native sensor buffer after unpack(), before development.
QByteArray compressDng(const quint16 *samples, int width, int height, int pitchBytes);
Error writeDng(const QString &destination, LibRaw &raw);
Error verifyDng(const QString &path, LibRaw &source);

} // namespace pro
