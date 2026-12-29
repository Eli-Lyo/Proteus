// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "XmlFormat.h"

#include <QIODevice>
#include <QJsonArray>
#include <QJsonObject>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {

constexpr qsizetype maxBytes = 32 * 1024 * 1024;
constexpr int maxDepth = 64;
constexpr int maxElements = 250000;
constexpr int maxFields = 4096;
constexpr QStringView jsonNamespace = u"http://www.w3.org/2005/xpath-functions";

bool recordPair(QStringView root, QStringView child)
{
    if (root == u"people" && child == u"person")
        return true;
    if (root == u"data" || root == u"root" || root == u"dataset")
        return child == u"record" || child == u"row" || child == u"item";
    return root.endsWith(u's') && root.chopped(1) == child;
}

QJsonValue wrapRoot(const QString &name, const QJsonValue &contents)
{
    const auto object = contents.toObject();
    if (object.size() == 1 && recordPair(name, object.constBegin().key())) {
        const auto entry = object.constBegin().value();
        const auto rows = entry.isArray() ? entry.toArray() : QJsonArray{ entry };
        const auto flatRow = [](const QJsonValue &row) {
            const auto fields = row.toObject();
            return !fields.isEmpty()
                   && std::all_of(fields.cbegin(), fields.cend(),
                                  [](const auto &v) { return v.isString(); });
        };
        if (std::all_of(rows.cbegin(), rows.cend(), flatRow))
            return rows;
    }
    return QJsonObject{ { name, contents } };
}

bool readScalar(QStringView type, const QString &text, QJsonValue &out)
{
    if (type == u"string") {
        out = text;
    } else if (type == u"null" && text.isEmpty()) {
        out = QJsonValue::Null;
    } else if (type == u"boolean") {
        const auto token = QStringView(text).trimmed();
        if (token == u"true" || token == u"1")
            out = true;
        else if (token == u"false" || token == u"0")
            out = false;
        else
            return false;
    } else if (type == u"number") {
        const auto token = text.trimmed().toUtf8();
        if (!token.contains('.') && !token.contains('E') && !token.contains('e')) {
            bool ok = false;
            token.toLongLong(&ok);
            if (!ok)
                return false;
        }
        out = QJsonValue::fromJson(token);
        if (!out.isDouble() || !qIsFinite(out.toDouble()))
            return false;
    } else {
        return false;
    }
    return true;
}

struct Reader {
    QXmlStreamReader xml;
    int elements = 0;
    qsizetype attributes = 0;
    bool typed = false;

    // On entry the reader is at a start tag. Return at its matching end tag.
    bool element(QJsonValue &out, int depth)
    {
        if (depth > maxDepth || ++elements > maxElements
            || (typed ? xml.namespaceUri() != jsonNamespace : !xml.namespaceUri().isEmpty()))
            return false;

        const auto tag = xml.name().toString();
        const auto attrs = xml.attributes();
        attributes += attrs.size();
        if (attrs.size() > maxFields || attributes > maxElements)
            return false;

        QJsonObject fields;
        if (!typed) {
            for (const auto &attr : attrs) {
                if (!attr.namespaceUri().isEmpty())
                    return false;
                fields.insert(u"@"_s + attr.name(), attr.value().toString());
            }
        }
        const bool map = typed && tag == u"map";
        const bool array = typed && tag == u"array";
        QJsonArray items;
        QString group;
        // Accumulate one run at a time to avoid copying the growing JSON array on
        // each duplicate. Refuse interleaved groups, which would lose their order.
        auto flushGroup = [&] {
            if (!items.isEmpty()) {
                fields.insert(group, items.size() == 1 ? QJsonValue(items.first())
                                                       : QJsonValue(std::move(items)));
                items = {};
            }
        };

        QString text;
        bool hasChildren = false;
        bool nonSpace = false;
        while (!xml.atEnd()) {
            const auto token = xml.readNext();
            if (token == QXmlStreamReader::Comment)
                continue;
            if (token == QXmlStreamReader::Characters) {
                nonSpace |= !xml.isWhitespace() || xml.isCDATA();
                if (hasChildren && nonSpace)
                    return false;
                if (!hasChildren)
                    text += xml.text();
                continue;
            }
            if (token == QXmlStreamReader::EndElement) {
                if (array || map) {
                    if (nonSpace)
                        return false;
                    out = array ? QJsonValue(std::move(items)) : QJsonValue(std::move(fields));
                } else if (typed) {
                    return readScalar(tag, text, out);
                } else {
                    flushGroup();
                    if (fields.isEmpty()) {
                        out = text;
                    } else {
                        if (!hasChildren && !text.isEmpty()) {
                            if (fields.size() >= maxFields)
                                return false;
                            fields.insert(u"#text"_s, text);
                        }
                        out = std::move(fields);
                    }
                }
                return true;
            }
            // Reject unresolved entities, DTD, processing instructions and mixed content.
            if (token != QXmlStreamReader::StartElement || nonSpace || (typed && !map && !array))
                return false;
            hasChildren = true;
            QString key;
            if (typed) {
                const auto childAttrs = xml.attributes();
                if (map) {
                    if (childAttrs.size() != 1 || childAttrs.first().qualifiedName() != u"key"
                        || fields.size() >= maxFields)
                        return false;
                    key = childAttrs.first().value().toString();
                    if (fields.contains(key))
                        return false;
                } else if (!childAttrs.isEmpty()) {
                    return false;
                }
            } else if (group != xml.name()) {
                flushGroup();
                group = xml.name().toString();
                if (fields.contains(group) || fields.size() >= maxFields)
                    return false;
            }
            QJsonValue child;
            if (!element(child, depth + 1))
                return false;
            if (map)
                fields.insert(key, child);
            else
                items.append(child);
        }
        return false;
    }
};

// Keep regular string tables convenient for other applications. Fall back to
// the typed mapping when a key cannot safely be used as an XML element name.
bool plainTable(const QJsonArray &rows)
{
    if (rows.isEmpty() || rows.size() > maxElements)
        return false;
    for (const auto row : rows) {
        const auto fields = row.toObject();
        if (fields.isEmpty() || fields.size() > maxFields)
            return false;
        for (auto i = fields.constBegin(); i != fields.constEnd(); ++i) {
            const auto name = i.key();
            if (!i.value().isString() || name.isEmpty()
                || name.startsWith(u"xml", Qt::CaseInsensitive)
                || !(name.front().isLetter() || name.front() == u'_'))
                return false;
            for (QChar c : name)
                if (!c.isLetterOrNumber() && c != u'_' && c != u'-' && c != u'.')
                    return false;
        }
    }
    return true;
}

// Limit the escaped document during serialization. Literal CR is normalized
// to LF by XML readers so preserve embedded CR/CRLF cells as character references.
class XmlBuffer final : public QIODevice {
public:
    QByteArray data;

    XmlBuffer()
    {
        open(QIODevice::WriteOnly);
    }

    bool isSequential() const override
    {
        return true;
    }

    qint64 readData(char *, qint64) override
    {
        return -1;
    }

    qint64 writeData(const char *bytes, qint64 length) override
    {
        QByteArrayView chunk(bytes, length);
        if (data.size() + length + 4 * chunk.count('\r') > maxBytes)
            return -1;
        while (true) {
            const auto pos = chunk.indexOf('\r');
            if (pos < 0)
                break;
            data.append(chunk.first(pos));
            data.append("&#13;");
            chunk = chunk.sliced(pos + 1);
        }
        data.append(chunk);
        return length;
    }
};

struct Writer {
    XmlBuffer buffer;
    QXmlStreamWriter xml{ &buffer };
    int elements = 0;

    bool element(const QJsonValue &value, int depth, const QString *key = nullptr)
    {
        if (depth > maxDepth || ++elements > maxElements || value.isUndefined())
            return false;
        const QStringView tag = value.isArray()    ? u"array"
                                : value.isObject() ? u"map"
                                : value.isString() ? u"string"
                                : value.isBool()   ? u"boolean"
                                : value.isDouble() ? u"number"
                                                   : u"null";
        xml.writeStartElement(tag);
        if (depth == 1)
            xml.writeDefaultNamespace(jsonNamespace);
        if (key)
            xml.writeAttribute(u"key", *key);
        if (value.isArray()) {
            const auto items = value.toArray();
            for (const auto item : items)
                if (!element(item, depth + 1))
                    return false;
        } else if (value.isObject()) {
            const auto fields = value.toObject();
            if (fields.size() > maxFields)
                return false;
            for (auto i = fields.constBegin(); i != fields.constEnd(); ++i) {
                const auto name = i.key();
                if (!element(i.value(), depth + 1, &name))
                    return false;
            }
        } else if (value.isString()) {
            xml.writeCharacters(value.toString());
        } else if (value.isDouble() || value.isBool()) {
            if (value.isDouble() && !qIsFinite(value.toDouble()))
                return false;
            xml.writeCharacters(value.toJson(QJsonValue::JsonFormat::Compact));
        }
        xml.writeEndElement();
        return !xml.hasError();
    }

    bool records(const QJsonArray &rows)
    {
        xml.writeStartElement(u"records");
        elements = 1;
        for (const auto row : rows) {
            const auto fields = row.toObject();
            elements += 1 + int(fields.size());
            if (elements > maxElements)
                return false;
            xml.writeStartElement(u"record");
            for (auto i = fields.constBegin(); i != fields.constEnd(); ++i)
                xml.writeTextElement(i.key(), i.value().toString());
            xml.writeEndElement();
            if (xml.hasError())
                return false;
        }
        xml.writeEndElement();
        return true;
    }
};

} // namespace

bool parseXmlData(const QByteArray &utf8, QJsonValue &value)
{
    if (utf8.isEmpty() || utf8.size() > maxBytes || !utf8.isValidUtf8())
        return false;
    // The caller already decoded the file (including UTF-16 with a BOM).
    Reader reader{ QXmlStreamReader(QString::fromUtf8(utf8)) };
    auto &xml = reader.xml;
    xml.setEntityExpansionLimit(256);
    QJsonValue result;
    bool seen = false;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::StartDocument || token == QXmlStreamReader::Comment
            || token == QXmlStreamReader::EndDocument
            || (token == QXmlStreamReader::Characters && xml.isWhitespace()))
            continue;
        if (token != QXmlStreamReader::StartElement || seen)
            return false;
        seen = true;
        reader.typed = xml.namespaceUri() == jsonNamespace;
        if (reader.typed && !xml.attributes().isEmpty())
            return false;
        const auto name = xml.name().toString();
        if (!reader.element(result, 1))
            return false;
        if (!reader.typed)
            result = wrapRoot(name, result);
    }
    if (!seen || xml.hasError())
        return false;
    value = std::move(result);
    return true;
}

bool writeXmlData(const QJsonValue &value, QByteArray &utf8)
{
    Writer writer;
    writer.xml.setStopWritingOnError(true);
    writer.xml.setAutoFormatting(true);
    writer.xml.setAutoFormattingIndent(2);
    writer.xml.writeStartDocument();
    const auto rows = value.toArray();
    if (!(plainTable(rows) ? writer.records(rows) : writer.element(value, 1)))
        return false;
    writer.xml.writeEndDocument();
    if (writer.xml.hasError())
        return false;
    utf8 = std::move(writer.buffer.data);
    return true;
}

} // namespace engineer
