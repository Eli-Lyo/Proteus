// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "ProImage.h"

namespace pro {

Error readIconFormat(const QString &path, const QString &suffix, bool decode, Image &out);
Error writeIconFormat(const QString &path, const QString &suffix, const QImage &pixels);

} // namespace pro
