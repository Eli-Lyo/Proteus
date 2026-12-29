// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "RecordFormats.h"
#include "RecordStream.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

#include <charconv>
#include <cmath>

namespace engineer {
namespace records {

using F = FileFormat;

bool tableText(QStringView text)
{
    for (const auto ch : text) {
        const auto u = ch.unicode();
        if ((u < 32 && u != '\r' && u != '\n' && u != '\t') || (u >= 127 && u <= 159))
            return false;
    }
    return text.isValidUtf16();
}

bool readField(QStringView &line, QChar delimiter, QString &value)
{
    if (line.startsWith(u'"')) {
        line = line.sliced(1);
        for (;;) {
            const auto end = line.indexOf(u'"');
            if (end < 0)
                return false;
            value += line.first(end);
            line = line.sliced(end + 1);
            if (!line.startsWith(u'"'))
                return true;
            value += u'"';
            line = line.sliced(1);
        }
    }
    qsizetype end = 0;
    for (const auto ch : line) {
        if (ch == delimiter || ch == u'\r' || ch == u'\n')
            break;
        if (ch == u'"')
            return false;
        ++end;
    }
    value = line.first(end).toString();
    line = line.sliced(end);
    return true;
}

bool readTableRow(QStringView &input, QChar delimiter, QStringList &headers, qsizetype &headerBytes,
                  qsizetype rowCount, QStringList *fields)
{
    const bool first = headers.isEmpty();
    // A column name is repeated in the JSON object for every row.
    if (!first
        && (rowCount >= maxRows || (rowCount + 1) * headers.size() > maxValues
            || (rowCount + 1) * headerBytes > maxBytes))
        return false;
    qsizetype col = 0;
    QSet<QString> names;
    for (;;) {
        QString field;
        if (col >= maxColumns || !readField(input, delimiter, field))
            return false;
        if (first) {
            if (field.trimmed().isEmpty() || names.contains(field))
                return false;
            headerBytes += field.toUtf8().size();
            names.insert(field);
            headers.append(field);
        } else {
            if (col >= headers.size())
                return false;
            if (fields)
                fields->append(std::move(field));
        }
        ++col;
        if (!input.startsWith(delimiter))
            break;
        input = input.sliced(1);
    }
    if (!input.isEmpty()) {
        if (input.first() != u'\n' && input.first() != u'\r')
            return false;
        input = input.sliced(input.startsWith(u"\r\n") ? 2 : 1);
    }
    return col == headers.size();
}

bool parseTable(QStringView input, QChar delimiter, QJsonValue &value, QStringList &headers)
{
    if (!tableText(input))
        return false;
    QJsonArray rows;
    qsizetype headerBytes = 0;
    while (!input.isEmpty()) {
        const bool first = headers.isEmpty();
        QStringList fields;
        if (!readTableRow(input, delimiter, headers, headerBytes, rows.size(), &fields))
            return false;
        if (!first) {
            QJsonObject row;
            for (qsizetype i = 0; i < headers.size(); ++i)
                row.insert(headers.at(i), fields.at(i));
            rows.append(row);
        }
    }
    if (rows.isEmpty())
        return false; // An empty JSON array would lose the column names.
    value = std::move(rows);
    return true;
}

bool digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

// Qt accepts some non-JSON number forms and can round out-of-range integers.
bool scanNumber(const char *&p, const char *end)
{
    const char *start = p;
    if (*p == '-')
        ++p;
    if (p == end || !digit(*p))
        return false;
    if (*p == '0' && p + 1 < end && digit(p[1]))
        return false;
    while (p < end && digit(*p))
        ++p;
    if (p == end || (*p != '.' && *p != 'e' && *p != 'E')) {
        qint64 integer;
        return std::from_chars(start, p, integer).ec == std::errc{};
    }
    if (*p == '.') {
        ++p;
        if (p == end || !digit(*p))
            return false;
        while (p < end && digit(*p))
            ++p;
    }
    if (p < end && (*p == 'e' || *p == 'E')) {
        ++p;
        if (p < end && (*p == '+' || *p == '-'))
            ++p;
        if (p == end || !digit(*p))
            return false;
        while (p < end && digit(*p))
            ++p;
    }
    return true;
}

bool scanString(const char *&p, const char *end)
{
    ++p;
    while (p < end) {
        if (static_cast<unsigned char>(*p) < 32)
            return false;
        if (*p == '"') {
            ++p;
            return true;
        }
        if (*p++ == '\\') {
            if (p == end || !QByteArrayView("\"\\/bfnrtu").contains(*p))
                return false;
            ++p; // Qt checks the four hex digits of a Unicode escape.
        }
    }
    return false;
}

// Check the resource budget before Qt allocates the tree. Count the key tokens
// before parsing so even escaped duplicate names cannot silently replace a value.
bool scanJson(QByteArrayView bytes, qsizetype &budget, qsizetype &keys, int outerDepth)
{
    int depth = 0;
    const char *p = bytes.begin();
    const char *end = bytes.end();
    while (p < end) {
        const char ch = *p;
        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == ',') {
            ++p;
        } else if (ch == ':') {
            ++keys;
            ++p;
        } else if (ch == ']' || ch == '}') {
            if (--depth < 0)
                return false;
            ++p;
        } else if (--budget < 0) {
            return false;
        } else if (ch == '[' || ch == '{') {
            if (++depth > maxDepth - outerDepth)
                return false;
            ++p;
        } else if (ch == '"') {
            if (!scanString(p, end))
                return false;
        } else if (ch == '-' || digit(ch)) {
            if (!scanNumber(p, end))
                return false;
        } else if (ch == 'n' || ch == 'f' || ch == 't') {
            // Qt checks the literal itself.
            const int length = ch == 'f' ? 5 : 4;
            if (end - p < length)
                return false;
            p += length;
        } else {
            return false;
        }
    }
    return depth == 0;
}

bool checkTree(const QJsonValue &value, qsizetype &keys, qsizetype &remaining, bool checkEscapes)
{
    if (value.isObject()) {
        const auto object = value.toObject();
        keys -= object.size();
        for (auto it = object.begin(); it != object.end(); ++it) {
            if ((checkEscapes && !it.key().isValidUtf16())
                || !checkTree(it.value(), keys, remaining, checkEscapes))
                return false;
        }
    } else if (value.isArray()) {
        const auto array = value.toArray();
        if (array.size() > maxRows)
            return false;
        for (const auto &item : array) {
            if (!checkTree(item, keys, remaining, checkEscapes))
                return false;
        }
    } else if (--remaining < 0) {
        return false;
    } else if (checkEscapes && value.isString()) {
        return value.toString().isValidUtf16();
    }
    return !value.isUndefined();
}

bool readJson(QByteArrayView bytes, JsonBudget &budget, QJsonValue &value, int outerDepth)
{
    qsizetype keys = 0;
    if (bytes.isEmpty() || !scanJson(bytes, budget.tokens, keys, outerDepth))
        return false;
    QJsonParseError error;
    auto parsed = QJsonValue::fromJson(bytes, &error);
    // Both callers supply validated UTF-8. Only a Unicode escape can introduce
    // an unpaired surrogate. Avoid materializing each key and value otherwise.
    const bool checkEscapes = bytes.contains("\\u");
    if (error.error != QJsonParseError::NoError
        || !checkTree(parsed, keys, budget.values, checkEscapes) || keys)
        return false;
    value = std::move(parsed);
    return true;
}

bool readLines(QByteArrayView input, JsonBudget &budget, QJsonValue &value)
{
    QJsonArray rows;
    while (!input.isEmpty()) {
        const auto end = input.indexOf('\n');
        QJsonValue object;
        if (rows.size() >= maxRows || !readJson(end < 0 ? input : input.first(end), budget, object)
            || !object.isObject())
            return false;
        rows.append(object);
        if (end < 0)
            break;
        input = input.sliced(end + 1);
    }
    if (rows.isEmpty())
        return false;
    value = std::move(rows);
    return true;
}

QJsonArray asRows(const QJsonValue &value)
{
    return value.isObject() ? QJsonArray{ value } : value.toArray();
}

bool Columns::include(const QJsonObject &row, qsizetype rows)
{
    for (auto it = row.begin(); it != row.end(); ++it) {
        const auto field = it.value();
        if (field.isObject() || field.isArray() || field.isUndefined()
            || (field.isDouble() && !std::isfinite(field.toDouble()))
            || (field.isString() && !tableText(field.toString())))
            return false;
        const auto name = it.key();
        if (names.contains(name))
            continue;
        if (name.trimmed().isEmpty() || !tableText(name) || names.size() >= maxColumns)
            return false;
        headerBytes += name.toUtf8().size();
        names.insert(name);
        headers.append(name);
    }
    return names.size() * rows <= maxValues && headerBytes * rows <= maxBytes;
}

bool collectColumns(const QJsonArray &rows, QStringList &headers)
{
    if (rows.isEmpty() || rows.size() > maxRows || headers.size() > maxColumns)
        return false;
    Columns columns;
    for (const auto &item : rows) {
        if (!item.isObject() || !columns.include(item.toObject(), rows.size()))
            return false;
    }
    if (headers.isEmpty())
        headers = std::move(columns.headers);
    else if (headers.size() != columns.names.size()
             || QSet<QString>(headers.cbegin(), headers.cend()) != columns.names)
        return false;
    return !headers.isEmpty();
}

bool appendField(QByteArray &out, QByteArray text, char delimiter, bool last)
{
    const bool quote = text.isEmpty() || text.startsWith("\xef\xbb\xbf") || text.contains(delimiter)
                       || text.contains('"') || text.contains('\r') || text.contains('\n');
    if (out.size() + text.size() + (quote ? 2 + text.count('"') : 0) + (last ? 2 : 1) > maxBytes)
        return false;
    if (quote)
        out += '"' + text.replace("\"", "\"\"") + '"';
    else
        out += text;
    out += last ? QByteArrayView("\r\n") : QByteArrayView(&delimiter, 1);
    return true;
}

bool appendColumns(QByteArray &out, const QStringList &headers, char delimiter,
                   const QJsonObject *row)
{
    for (qsizetype i = 0; i < headers.size(); ++i) {
        const auto &name = headers.at(i);
        QByteArray text;
        if (!row) {
            text = name.toUtf8();
        } else {
            const auto field = row->value(name);
            if (field.isString())
                text = field.toString().toUtf8();
            else if (!field.isNull() && !field.isUndefined())
                text = field.toJson(QJsonValue::JsonFormat::Compact);
        }
        if (!appendField(out, std::move(text), delimiter, i + 1 == headers.size()))
            return false;
    }
    return true;
}

bool writeTable(const QJsonArray &rows, QStringList headers, char delimiter, QByteArray &out)
{
    if (!collectColumns(rows, headers) || !appendColumns(out, headers, delimiter))
        return false;
    for (const auto &item : rows) {
        const auto row = item.toObject();
        if (!appendColumns(out, headers, delimiter, &row))
            return false;
    }
    return true;
}

} // namespace records

using namespace records;

bool parseRecords(FileFormat format, const QByteArray &utf8, QJsonValue &value,
                  QStringList *headers)
{
    if (utf8.size() > maxBytes || !utf8.isValidUtf8())
        return false;
    QByteArrayView bytes(utf8);
    if (bytes.startsWith("\xef\xbb\xbf"))
        bytes = bytes.sliced(3);
    if (headers)
        headers->clear();
    if (format == F::Csv || format == F::Tsv) {
        QStringList names;
        if (!parseTable(QString::fromUtf8(bytes), format == F::Csv ? u',' : u'\t', value, names))
            return false;
        if (headers)
            *headers = std::move(names);
        return true;
    }
    JsonBudget budget;
    if (format == F::Json)
        return readJson(bytes, budget, value);
    return format == F::Jsonl && readLines(bytes, budget, value);
}

bool tableCompatible(const QJsonValue &value)
{
    QStringList names;
    return collectColumns(asRows(value), names);
}

bool jsonLinesCompatible(const QJsonValue &value)
{
    const auto rows = asRows(value);
    if (rows.isEmpty() || rows.size() > maxRows)
        return false;
    for (const auto &item : rows) {
        if (!item.isObject())
            return false;
    }
    return true;
}

bool writeRecords(FileFormat format, const QJsonValue &value, QByteArray &utf8,
                  const QStringList &headers)
{
    QByteArray result;
    if (format == F::Csv || format == F::Tsv) {
        if (!writeTable(asRows(value), headers, format == F::Csv ? ',' : '\t', result))
            return false;
    } else if (format == F::Json && !value.isUndefined()) {
        result = value.toJson(QJsonValue::JsonFormat::Compact);
        if (result.size() > maxBytes)
            return false;
    } else if (format == F::Jsonl && jsonLinesCompatible(value)) {
        const auto rows = asRows(value);
        for (const auto &item : rows) {
            const auto line = QJsonValue(item).toJson(QJsonValue::JsonFormat::Compact);
            if (result.size() + line.size() + 1 > maxBytes)
                return false;
            result += line;
            result += '\n';
        }
    } else {
        return false;
    }
    utf8 = std::move(result);
    return true;
}

} // namespace engineer
