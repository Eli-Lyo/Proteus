// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "DataEngine.h"

#include "ConfigFormats.h"
#include "RecordFormats.h"
#include "RecordStream.h"
#include "XmlFormat.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringConverter>

#include <algorithm>
#include <exception>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {
using F = FileFormat;
using I = ImportIssue;
using E = ConversionError;
using Enc = TextEncoding;

constexpr qint64 byteLimit = records::maxBytes;

bool readExact(QFile &file, qint64 expected, QByteArray &bytes)
{
    if (expected < 0 || expected > byteLimit)
        return false;
    // QFile allocates for the requested length. Allow one extra byte to detect growth.
    bytes = file.read(expected + 1);
    return file.error() == QFileDevice::NoError && bytes.size() == expected
           && file.size() == expected;
}

} // namespace

namespace records {
Enc detect(const QByteArray &bytes)
{
    if (bytes.startsWith("\xff\xfe"))
        return Enc::Utf16LE;
    if (bytes.startsWith("\xfe\xff"))
        return Enc::Utf16BE;
    return bytes.startsWith("\xef\xbb\xbf") ? Enc::Utf8Bom : Enc::Utf8;
}

QString description(Enc encoding)
{
    switch (encoding) {
    case Enc::Utf8Bom:
        return u"UTF-8 BOM"_s;
    case Enc::Utf16LE:
        return u"UTF-16 LE"_s;
    case Enc::Utf16BE:
        return u"UTF-16 BE"_s;
    default:
        return u"UTF-8"_s;
    }
}

} // namespace records

namespace {
using records::description;
using records::detect;
using records::normalizeLines;

bool decode(const QByteArray &bytes, Enc encoding, QString &text)
{
    const bool wide = encoding == Enc::Utf16LE || encoding == Enc::Utf16BE;
    if (wide && bytes.size() % 2)
        return false;
    QStringDecoder decoder(wide ? QStringConverter::Utf16 : QStringConverter::Utf8,
                           QStringConverter::Flag::Stateless);
    text = decoder(bytes);
    if (decoder.hasError() || text.isEmpty() || !text.isValidUtf16())
        return false;
    for (const auto c : text)
        if (c.unicode() < 32 && c != u'\n' && c != u'\r' && c != u'\t' && c != u'\f')
            return false;
    return true;
}

QByteArray encode(const QString &text, Enc encoding)
{
    if (encoding == Enc::Utf8)
        return text.toUtf8();
    if (encoding == Enc::Utf8Bom)
        return QByteArray("\xef\xbb\xbf") + text.toUtf8();
    if (encoding != Enc::Utf16LE && encoding != Enc::Utf16BE)
        return {};
    QStringEncoder encoder(encoding == Enc::Utf16LE ? QStringConverter::Utf16LE
                                                    : QStringConverter::Utf16BE,
                           QStringConverter::Flag::WriteBom | QStringConverter::Flag::Stateless);
    return encoder(text);
}

} // namespace

void records::normalizeLines(QString &text, LineEnding mode)
{
    if (mode == LineEnding::Automatic)
        return;
    text.replace(u"\r\n"_s, u"\n"_s);
    text.replace(u'\r', u'\n');
    if (mode == LineEnding::CRLF)
        text.replace(u"\n"_s, u"\r\n"_s);
}

namespace {
bool readValue(F format, const QByteArray &utf8, QJsonValue &value, QStringList *headers = nullptr)
{
    if (format == F::Yaml || format == F::Toml)
        return parseConfig(format, utf8, value);
    if (format == F::Xml)
        return parseXmlData(utf8, value);
    return parseRecords(format, utf8, value, headers);
}

bool writeValue(F target, const QJsonValue &value, QByteArray &utf8, const QStringList &headers)
{
    if (target == F::Yaml || target == F::Toml)
        return writeConfig(target, value, utf8);
    if (target == F::Xml)
        return writeXmlData(value, utf8);
    return writeRecords(target, value, utf8, headers);
}

bool hasNull(const QJsonValue &v)
{
    if (v.isArray()) {
        const auto array = v.toArray();
        return std::any_of(array.begin(), array.end(), [](const auto &x) { return hasNull(x); });
    }
    if (v.isObject()) {
        const auto object = v.toObject();
        return std::any_of(object.begin(), object.end(), [](const auto &x) { return hasNull(x); });
    }
    return v.isNull();
}

bool canceledNow(const CancelCheck &canceled)
{
    return canceled && canceled();
}
} // namespace

QList<FileFormat> dataTargets(F input)
{
    if (!isDataFormat(input))
        return {};
    QList<F> choices{ F::Json, F::Csv, F::Tsv, F::Jsonl, F::Yaml, F::Toml, F::Xml };
    if (input == F::Csv || input == F::Tsv || input == F::Jsonl)
        choices.removeAll(F::Toml);
    // Prefer a useful conversion over copying on a new queue.
    choices.removeAll(input);
    choices.append(input);
    return choices;
}

ImportIssue inspectData(QFile &file, FileSource &source, bool requireTable,
                        const CancelCheck &canceled)
try {
    const auto size = file.size();
    if (size > byteLimit)
        return I::TooLarge;
    if (size >= records::blockSize && records::streamable(source.format)) {
        if (const auto result = records::inspect(file, source, requireTable, canceled))
            return *result;
    }
    QByteArray bytes;
    if (!file.seek(0) || !readExact(file, size, bytes))
        return I::Unreadable;
    const auto encoding = detect(bytes);
    source.textEncoding = description(encoding);
    QString text;
    if (!decode(bytes, encoding, text))
        return I::InvalidText;
    bytes.clear();
    if (source.format == F::Txt)
        return I::None;
    if (canceledNow(canceled))
        return I::Canceled;
    QJsonValue value;
    const auto utf8 = text.toUtf8();
    if ((source.format == F::Yaml || source.format == F::Toml) && utf8.size() > 4 * 1024 * 1024)
        return I::TooLarge;
    if (!readValue(source.format, utf8, value)) {
        // Headerless/ragged CSV remains usable with Office and for plain text re-encoding.
        if (source.format == F::Csv && !requireTable) {
            source.dataOutputs = { F::Csv };
            return I::None;
        }
        return I::InvalidData;
    }
    if (canceledNow(canceled))
        return I::Canceled;
    const bool table = tableCompatible(value);
    const bool lines = jsonLinesCompatible(value);
    const bool toml = value.isObject() && !hasNull(value);
    if (lines || table)
        source.dataRecords = value.isArray() ? int(value.toArray().size()) : 1;
    source.dataOutputs = dataTargets(source.format);
    source.dataOutputs.removeIf([&](F target) {
        if (target == source.format)
            return false;
        return ((target == F::Csv || target == F::Tsv) && !table) || (target == F::Jsonl && !lines)
               || (target == F::Toml && !toml);
    });
    return I::None;
} catch (const std::bad_alloc &) {
    return I::TooLarge;
} catch (const std::exception &) {
    return I::InvalidData;
}

ConversionError convertData(QFile &input, F format, F target, const QString &path,
                            const ConversionOptions &options, const CancelCheck &canceled,
                            const ProgressCallback &progress)
try {
    const bool same = format == target;
    if ((same && !supportsTextOptions(format)) || (!same && !dataTargets(format).contains(target))
        || (options.rewriteText() && !supportsTextOptions(target)))
        return E::UnsupportedTarget;
    if (!same && input.size() >= records::blockSize && records::streamable(format)
        && records::streamable(target)) {
        if (const auto result =
                records::convert(input, format, target, path, options, canceled, progress))
            return *result;
    }
    QByteArray bytes;
    if (!input.seek(0) || !readExact(input, input.size(), bytes))
        return E::Unreadable;
    const auto srcEncoding = detect(bytes);
    QString text;
    if (!decode(bytes, srcEncoding, text))
        return E::UnsupportedSource;
    bytes.clear();
    if (canceledNow(canceled))
        return E::None;

    QJsonValue value;
    if (!same) {
        QStringList headers;
        if (!readValue(format, text.toUtf8(), value, &headers))
            return E::UnsupportedSource;
        QByteArray output;
        if (canceledNow(canceled))
            return E::None;
        if (!writeValue(target, value, output, headers))
            return E::DataMapping;
        if (output.size() > byteLimit)
            return E::DataLimit;
        text = QString::fromUtf8(output);
    }
    normalizeLines(text, options.lineEnding);
    const auto enc = options.encoding != Enc::Automatic ? options.encoding
                     : same                             ? srcEncoding
                                                        : Enc::Utf8;
    const auto encoded = encode(text, enc);
    if (encoded.size() > byteLimit)
        return E::DataLimit;
    if (encoded.isEmpty())
        return E::DataMapping;
    if (canceledNow(canceled))
        return E::None;
    QFile stage(path);
    if (!stage.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        || stage.write(encoded) != encoded.size() || !stage.flush())
        return E::Write;
    stage.close();
    QByteArray saved;
    if (!stage.open(QIODevice::ReadOnly) || stage.size() != encoded.size()
        || !readExact(stage, encoded.size(), saved))
        return E::Validation;
    QString checked;
    if (saved != encoded || !decode(saved, detect(saved), checked) || checked != text)
        return E::Validation;
    saved.clear();
    if (same || canceledNow(canceled))
        return E::None;

    // Reparse before publication. Tabular output intentionally projects values to text.
    QJsonValue roundTrip;
    if (!readValue(target, checked.toUtf8(), roundTrip))
        return E::Validation;
    if (target == F::Csv || target == F::Tsv) {
        const auto count = value.isArray() ? value.toArray().size() : 1;
        if (!roundTrip.isArray() || roundTrip.toArray().size() != count)
            return E::Validation;
    } else if (target == F::Jsonl && value.isObject()) {
        if (roundTrip != QJsonValue(QJsonArray{ value }))
            return E::Validation;
    } else if (roundTrip != value) {
        return E::Validation;
    }
    return E::None;
} catch (const std::bad_alloc &) {
    return E::DataLimit;
} catch (const std::exception &) {
    return E::DataMapping;
}
} // namespace engineer
