// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/FileSource.h"

#include <QByteArray>
#include <QJsonValue>

namespace engineer {

// Input has already been decoded to UTF-8. Reject values outside the supported
// JSON-compatible subset. On failure the caller's output is left unchanged.
bool parseConfig(FileFormat format, const QByteArray &utf8, QJsonValue &value);
bool writeConfig(FileFormat format, const QJsonValue &value, QByteArray &utf8);

} // namespace engineer
