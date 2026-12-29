// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/FileSource.h"

class QImage;

namespace engineer {

// Import probes read metadata only. Pixel decoding is opt-in and uses the same content checks.
Inspection inspectImage(const QString &path, QImage *pixels = nullptr,
                        const FileSource *expected = nullptr);

} // namespace engineer
