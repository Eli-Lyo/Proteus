// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include <QtGlobal>

namespace engineer::archiveTool {

enum class Error { None, Read, Corrupt, Unsupported, Mismatch, Limit, Write, Verify };
constexpr qint64 maxEncoded = 4ll << 30;
constexpr qint64 maxExpanded = 8ll << 30;
constexpr int maxEntries = 20000;

} // namespace engineer::archiveTool
