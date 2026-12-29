// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ConfigFormats.h"

#define TOML_ENABLE_WINDOWS_COMPAT 0
#define TOML_ENABLE_FORMATTERS 0
#define TOML_MAX_NESTED_VALUES 32
#include <toml.hpp>
#include <yaml.h>

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QStringDecoder>

#include <cmath>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {

constexpr qsizetype maxConfigBytes = 4 * 1024 * 1024;
constexpr int maxDepth = 32;
constexpr int maxNodes = 100000;

QString decode(const char *data, size_t length)
{
    // A BOM inside a string is user data, including at the start of a quoted scalar.
    QStringDecoder decoder(QStringConverter::Utf8, QStringConverter::Flag::Stateless
                                                       | QStringConverter::Flag::ConvertInitialBom);
    return decoder(QByteArrayView(data, qsizetype(length)));
}

QJsonValue plainValue(const QString &s)
{
    // YAML 1.2 core schema. Quoted and block scalars never come through this path.
    if (s.isEmpty() || s == "~"_L1 || s == "null"_L1 || s == "NULL"_L1 || s == "Null"_L1)
        return QJsonValue::Null;
    if (s == "true"_L1 || s == "True"_L1 || s == "TRUE"_L1)
        return true;
    if (s == "false"_L1 || s == "False"_L1 || s == "FALSE"_L1)
        return false;
    if (!s.front().isDigit() && s.front() != u'+' && s.front() != u'-' && s.front() != u'.')
        return s;

    static const QRegularExpression integer(uR"(\A(?:[+-]?[0-9]+|0o[0-7]+|0x[0-9A-Fa-f]+)\z)"_s);
    static const QRegularExpression floating(
        uR"(\A[+-]?(?:\.[0-9]+|[0-9]+(?:\.[0-9]*)?)(?:[eE][+-]?[0-9]+)?\z)"_s);
    static const QRegularExpression special(uR"(\A(?:[+-]?\.inf|\.nan)\z)"_s,
                                            QRegularExpression::CaseInsensitiveOption);
    bool ok = false;
    if (integer.matchView(s).hasMatch()) {
        const int base = s.startsWith("0o"_L1) ? 8 : s.startsWith("0x"_L1) ? 16 : 10;
        const qint64 number = QStringView(s).sliced(base == 10 ? 0 : 2).toLongLong(&ok, base);
        return ok ? QJsonValue(number) : QJsonValue(QJsonValue::Undefined);
    }
    if (floating.matchView(s).hasMatch()) {
        const double number = s.toDouble(&ok);
        return ok && std::isfinite(number) ? QJsonValue(number) : QJsonValue(QJsonValue::Undefined);
    }
    return special.matchView(s).hasMatch() ? QJsonValue(QJsonValue::Undefined) : QJsonValue(s);
}

class YamlReader {
public:
    ~YamlReader()
    {
        yaml_event_delete(&event);
        if (initialized)
            yaml_parser_delete(&parser);
    }

    bool read(const QByteArray &input, QJsonValue &out)
    {
        initialized = yaml_parser_initialize(&parser) != 0;
        if (!initialized)
            return false;
        yaml_parser_set_encoding(&parser, YAML_UTF8_ENCODING);
        yaml_parser_set_input_string(&parser,
                                     reinterpret_cast<const unsigned char *>(input.constData()),
                                     size_t(input.size()));
        if (next() != YAML_STREAM_START_EVENT || next() != YAML_DOCUMENT_START_EVENT)
            return false;
        const auto &doc = event.data.document_start;
        if ((doc.version_directive
             && (doc.version_directive->major != 1 || doc.version_directive->minor != 2))
            || doc.tag_directives.start != doc.tag_directives.end)
            return false;
        next();
        return node(out, 0) && next() == YAML_DOCUMENT_END_EVENT && next() == YAML_STREAM_END_EVENT;
    }

private:
    yaml_event_type_t next()
    {
        yaml_event_delete(&event);
        return yaml_parser_parse(&parser, &event) ? event.type : YAML_NO_EVENT;
    }

    bool scalar(QJsonValue &out) const
    {
        const auto &s = event.data.scalar;
        if (s.tag || s.anchor)
            return false;
        const QString text = decode(reinterpret_cast<const char *>(s.value), s.length);
        out = s.style == YAML_PLAIN_SCALAR_STYLE ? plainValue(text) : QJsonValue(text);
        return !out.isUndefined();
    }

    bool node(QJsonValue &out, int depth)
    {
        if (depth > maxDepth || ++nodes > maxNodes)
            return false;
        switch (event.type) {
        case YAML_SCALAR_EVENT:
            return scalar(out);
        case YAML_SEQUENCE_START_EVENT: {
            if (event.data.sequence_start.tag || event.data.sequence_start.anchor)
                return false;
            QJsonArray array;
            while (next() != YAML_SEQUENCE_END_EVENT) {
                QJsonValue item;
                if (!node(item, depth + 1))
                    return false;
                array.append(item);
            }
            out = std::move(array);
            return true;
        }
        case YAML_MAPPING_START_EVENT: {
            if (event.data.mapping_start.tag || event.data.mapping_start.anchor)
                return false;
            // Insert into QJsonObject in sorted order, even for wide mappings
            // whose keys arrive in reverse order.
            QMap<QString, QJsonValue> fields;
            while (next() != YAML_MAPPING_END_EVENT) {
                QJsonValue key;
                if (event.type != YAML_SCALAR_EVENT || !scalar(key) || !key.isString())
                    return false;
                const QString name = key.toString();
                if (fields.contains(name)
                    || (name == "<<"_L1 && event.data.scalar.style == YAML_PLAIN_SCALAR_STYLE))
                    return false;
                next();
                QJsonValue child;
                if (!node(child, depth + 1))
                    return false;
                fields.insert(name, child);
            }
            QJsonObject object;
            for (auto it = fields.cbegin(); it != fields.cend(); ++it)
                object.insert(it.key(), it.value());
            out = std::move(object);
            return true;
        }
        default:
            // This includes aliases, parse errors and premature end of the stream.
            return false;
        }
    }

    yaml_parser_t parser{};
    yaml_event_t event{};
    bool initialized = false;
    int nodes = 0;
};

bool fromToml(const toml::node &src, QJsonValue &out, int &nodes, int depth)
{
    if (depth > maxDepth || ++nodes > maxNodes)
        return false;
    if (const auto *table = src.as_table()) {
        QJsonObject object;
        for (const auto &[name, value] : *table) {
            QJsonValue child;
            if (!fromToml(value, child, nodes, depth + 1))
                return false;
            object.insert(decode(name.data(), name.length()), child);
        }
        out = std::move(object);
    } else if (const auto *array = src.as_array()) {
        QJsonArray list;
        for (const auto &item : *array) {
            QJsonValue child;
            if (!fromToml(item, child, nodes, depth + 1))
                return false;
            list.append(child);
        }
        out = std::move(list);
    } else if (const auto *text = src.as_string()) {
        out = decode(text->get().data(), text->get().size());
    } else if (const auto *boolean = src.as_boolean()) {
        out = boolean->get();
    } else if (const auto *integer = src.as_integer()) {
        out = qint64(integer->get());
    } else if (const auto *number = src.as_floating_point()) {
        if (!std::isfinite(number->get()))
            return false;
        out = number->get();
    } else {
        // TOML's typed dates and times cannot survive a JSON round trip.
        return false;
    }
    return true;
}

// Both formats accept JSON-style quoted scalars. Escape additional control
// characters and Unicode line breaks before either parser can normalize them.
QByteArray quoted(const QString &text)
{
    QByteArray bytes = QJsonValue(text).toJson(QJsonValue::JsonFormat::Compact);
    bytes.replace('\x7f', "\\u007f");
    bytes.replace("\xc2\x85", "\\u0085");
    bytes.replace("\xe2\x80\xa8", "\\u2028");
    bytes.replace("\xe2\x80\xa9", "\\u2029");
    return bytes;
}

QByteArray fieldName(const QString &name)
{
    static const QRegularExpression simple(uR"(\A[A-Za-z_][A-Za-z0-9_-]*\z)"_s);
    // Some widely used YAML readers still apply 1.1 booleans to unquoted keys.
    static const QRegularExpression legacyBool(uR"(\A(?:yes|no|on|off|y|n)\z)"_s,
                                               QRegularExpression::CaseInsensitiveOption);
    if (simple.matchView(name).hasMatch() && plainValue(name).isString()
        && !legacyBool.matchView(name).hasMatch())
        return name.toUtf8();
    return quoted(name);
}

QByteArray scalarBytes(const QJsonValue &value)
{
    if (value.isString())
        return quoted(value.toString());
    auto bytes = value.toJson(QJsonValue::JsonFormat::Compact);
    if (value.isDouble() && !bytes.contains('.')) {
        // Preserve scientific notation as a number in older YAML readers too.
        const auto exponent = bytes.indexOf('e');
        if (exponent >= 0)
            bytes.insert(exponent, ".0");
        else if (bytes.size() >= 19) {
            bool integer = false;
            bytes.toLongLong(&integer);
            if (!integer)
                bytes += ".0";
        }
    }
    return bytes;
}

bool writeNode(const QJsonValue &value, bool toml, QByteArray &out, int &nodes, int depth)
{
    if (depth > maxDepth || ++nodes > maxNodes || out.size() > maxConfigBytes)
        return false;
    const auto map = value.toObject();
    const auto array = value.toArray();
    const bool root = depth == 0;
    if (map.isEmpty() && array.isEmpty()) {
        if (value.isUndefined() || (toml && value.isNull())
            || (value.isDouble() && !std::isfinite(value.toDouble())))
            return false;
        if (toml && root && value.isObject())
            out += "# Empty table";
        else {
            if (!toml && !root)
                out += ' ';
            out += scalarBytes(value);
        }
        return out.size() <= maxConfigBytes;
    }

    // TOML uses key/value lines and inline tables. YAML uses indented blocks.
    const bool nestedToml = toml && !root;
    if (nestedToml)
        out += value.isObject() ? '{' : '[';
    bool first = true;
    auto separate = [&] {
        if (!first)
            out += nestedToml ? ", " : "\n";
        else if (!toml && !root)
            out += '\n';
        if (!toml)
            out += QByteArray(2 * depth, ' ');
        first = false;
    };
    for (auto it = map.cbegin(); it != map.cend(); ++it) {
        separate();
        out += fieldName(it.key());
        out += toml ? " = " : ":";
        if (!writeNode(it.value(), toml, out, nodes, depth + 1))
            return false;
    }
    for (const auto &item : array) {
        separate();
        if (!toml)
            out += '-';
        if (!writeNode(item, toml, out, nodes, depth + 1))
            return false;
    }
    if (nestedToml)
        out += value.isObject() ? '}' : ']';
    return out.size() <= maxConfigBytes;
}

} // namespace

bool parseConfig(FileFormat format, const QByteArray &utf8, QJsonValue &value)
{
    if (utf8.isEmpty() || utf8.size() > maxConfigBytes || utf8.contains('\0')
        || !utf8.isValidUtf8())
        return false;
    QJsonValue result;
    if (format == FileFormat::Yaml) {
        if (!YamlReader().read(utf8, result))
            return false;
    } else if (format == FileFormat::Toml) {
        try {
            auto table = toml::parse(std::string_view(utf8.constData(), size_t(utf8.size())));
            int nodes = 0;
            if (!fromToml(table, result, nodes, 0))
                return false;
        } catch (const toml::parse_error &) {
            return false;
        }
    } else
        return false;
    value = std::move(result);
    return true;
}

bool writeConfig(FileFormat format, const QJsonValue &value, QByteArray &utf8)
{
    const bool toml = format == FileFormat::Toml;
    if (toml ? !value.isObject() : format != FileFormat::Yaml)
        return false;
    QByteArray result;
    int nodes = 0;
    if (!writeNode(value, toml, result, nodes, 0))
        return false;
    result += '\n';
    QJsonValue check;
    if (!parseConfig(format, result, check) || check != value)
        return false;
    utf8 = std::move(result);
    return true;
}

} // namespace engineer
