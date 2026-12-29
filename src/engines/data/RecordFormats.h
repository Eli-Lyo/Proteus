// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/FileSource.h"

#include <QByteArray>
#include <QJsonValue>

namespace engineer {

// Tables and JSON Lines decode as arrays of objects. Carry the header separately
// on table-to-table routes because QJsonObject sorts its keys.
bool parseRecords(FileFormat format, const QByteArray &utf8, QJsonValue &value,
                  QStringList *headers = nullptr);
bool writeRecords(FileFormat format, const QJsonValue &value, QByteArray &utf8,
                  const QStringList &headers = {});
bool tableCompatible(const QJsonValue &value);
bool jsonLinesCompatible(const QJsonValue &value);

} // namespace engineer
