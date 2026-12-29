// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include <QByteArray>
#include <QJsonValue>

namespace engineer {
// Ordinary record sets become arrays of objects. Other XML uses the root name,
// @attributes, #text and arrays of repeated children. Typed JSON values use the
// map/array/scalar subset of the XPath 3.1 XML representation of JSON.
bool parseXmlData(const QByteArray &utf8, QJsonValue &value);
bool writeXmlData(const QJsonValue &value, QByteArray &utf8);
} // namespace engineer
