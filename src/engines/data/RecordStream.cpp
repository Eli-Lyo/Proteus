// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "RecordStream.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonObject>
#include <QStringConverter>

#include <algorithm>

namespace engineer::records {
namespace {
using F = FileFormat;
using E = ConversionError;
using I = ImportIssue;
using Enc = TextEncoding;

bool delimited(F format)
{
    return format == F::Csv || format == F::Tsv;
}

enum class Status { Ok, Document, Read, InvalidText, InvalidData, Canceled, Write };
using Consumer = std::function<bool(const QJsonObject &, const QStringList &)>;

// Weight the optional schema pass, conversion and readback equally. Only publication reaches 100.
struct ScanProgress {
    const ProgressCallback &report;
    int passes;
    int completed = 0;
    int last = 0;

    void update(qint64 processed, qint64 size)
    {
        if (!report)
            return;
        const int value = int(99 * (completed * size + processed) / (passes * size));
        if (value > last) {
            last = value;
            report(value);
        }
    }
};

// Backed by at most one unfinished logical record and a fixed-size decoded block.
// The caller can inspect without constructing JSON objects for delimited rows.
class Reader {
public:
    explicit Reader(F format, bool collectColumns = true)
        : m_format(format)
        , m_table(collectColumns)
    {
    }

    Status scan(QFile &file, const CancelCheck &cancel, const Consumer &consume = {},
                QCryptographicHash *hash = nullptr, ScanProgress *progress = nullptr)
    {
        const auto size = file.size();
        if (size < 0 || size > maxBytes || !file.seek(0))
            return Status::Read;
        encoding = detect(file.peek(3));
        const bool wide = encoding == Enc::Utf16LE || encoding == Enc::Utf16BE;
        if (wide && (size & 1))
            return Status::InvalidText;
        QStringDecoder decoder(wide ? QStringConverter::Utf16 : QStringConverter::Utf8);
        qint64 utf8Bytes = 0;
        QChar high;
        auto status = Status::Ok;
        for (qint64 left = size; left > 0;) {
            if (cancel && cancel())
                return Status::Canceled;
            const auto length = qMin<qint64>(left, blockSize);
            const auto bytes = file.read(length);
            if (bytes.size() != length || file.error() != QFileDevice::NoError)
                return Status::Read;
            left -= length;
            if (hash)
                hash->addData(bytes);
            QString text = decoder(bytes);
            if (decoder.hasError())
                return Status::InvalidText;
            if (!high.isNull()) {
                text.prepend(high);
                high = {};
            }
            if (!text.isEmpty() && text.back().isHighSurrogate()) {
                high = text.back();
                text.chop(1);
            }
            if (!text.isValidUtf16())
                return Status::InvalidText;
            for (const auto ch : std::as_const(text)) {
                if (ch.unicode() < 32 && ch != u'\n' && ch != u'\r' && ch != u'\t' && ch != u'\f')
                    return Status::InvalidText;
            }
            utf8Bytes += wide ? text.toUtf8().size() : bytes.size();
            if (utf8Bytes > maxBytes)
                status = Status::InvalidData;
            // Continue validating text even after a ragged CSV row. Office can still
            // open a non-table CSV, but only when the entire file is valid text.
            if (status == Status::Ok)
                status = split(text, consume, cancel);
            if (status != Status::Ok && status != Status::InvalidData)
                return status;
            if (progress && left && status == Status::Ok && (m_format != F::Json || m_started))
                progress->update(size - left, size);
        }
        if (file.size() != size || !file.read(1).isEmpty() || file.error() != QFileDevice::NoError)
            return Status::Read;
        if (!high.isNull()
            || decoder.finalize().error != QStringConverter::FinalizeResultError::NoError)
            return Status::InvalidText;
        if (status != Status::Ok)
            return status;
        if (m_format == F::Json) {
            if (!m_closed)
                return Status::InvalidData;
        } else {
            if (!m_partial.isEmpty()) {
                status = record(m_partial, consume);
                if (status != Status::Ok)
                    return status;
            }
            if (!rows)
                return Status::InvalidData;
        }
        if (progress && size > 0) {
            progress->update(size, size);
            ++progress->completed;
        }
        return cancel && cancel() ? Status::Canceled : Status::Ok;
    }

    bool lines() const
    {
        return rows > 0 && m_objects;
    }
    bool table() const
    {
        return lines() && m_table && !columns.headers.isEmpty();
    }
    Enc encoding = Enc::Automatic;
    Columns columns;
    int rows = 0;

private:
    Status record(QStringView line, const Consumer &consume)
    {
        QJsonObject row;
        if (delimited(m_format)) {
            const auto sep = m_format == F::Csv ? u',' : u'\t';
            const bool first = columns.headers.isEmpty();
            m_fields.clear();
            if (!tableText(line)
                || !readTableRow(line, sep, columns.headers, columns.headerBytes, rows,
                                 consume ? &m_fields : nullptr)
                || !line.isEmpty())
                return Status::InvalidData;
            if (first)
                return Status::Ok;
        } else {
            QJsonValue value;
            if (rows >= maxRows
                || !readJson(line.toUtf8(), m_budget, value, m_format == F::Json ? 1 : 0))
                return Status::InvalidData;
            if (!value.isObject()) {
                if (m_format == F::Jsonl || consume)
                    return Status::InvalidData;
                m_objects = false;
            }
            row = value.toObject();
            if (m_objects && m_table && !consume)
                m_table = columns.include(row, rows + 1);
        }
        ++rows;
        return consume && !consume(row, m_fields) ? Status::Write : Status::Ok;
    }

    // Row boundaries are found outside quoted fields. Escaped CSV quotes toggle
    // twice. JSON string escapes and nested arrays can straddle a block boundary.
    Status split(QStringView text, const Consumer &consume, const CancelCheck &cancel)
    {
        qsizetype first = 0;
        for (qsizetype i = 0; i < text.size(); ++i) {
            const auto ch = text[i];
            if (delimited(m_format)) {
                if (m_skipLf) {
                    m_skipLf = false;
                    if (ch == u'\n') {
                        first = i + 1;
                        continue;
                    }
                }
                if (ch == u'"')
                    m_quoted = !m_quoted;
                if (m_quoted || (ch != u'\r' && ch != u'\n'))
                    continue;
                m_skipLf = ch == u'\r';
            } else if (m_format == F::Jsonl) {
                if (ch != u'\n')
                    continue;
            } else if (!m_started || m_closed) {
                first = i + 1;
                if (ch == u' ' || ch == u'\t' || ch == u'\r' || ch == u'\n')
                    continue;
                if (m_closed)
                    return Status::InvalidData;
                if (ch != u'[')
                    return Status::Document;
                m_started = true;
                --m_budget.tokens; // Outer array.
                continue;
            } else if (m_quoted) {
                if (m_escape)
                    m_escape = false;
                else if (ch == u'\\')
                    m_escape = true;
                else if (ch == u'"')
                    m_quoted = false;
                continue;
            } else if (ch == u'"') {
                m_quoted = true;
                continue;
            } else if (ch == u'[' || ch == u'{') {
                if (++m_depth >= maxDepth)
                    return Status::InvalidData;
                continue;
            } else if (ch == u']' && m_depth == 0) {
                m_closed = true;
            } else if (ch == u']' || ch == u'}') {
                if (--m_depth < 0)
                    return Status::InvalidData;
                continue;
            } else if (m_depth || ch != u',') {
                continue;
            }
            if ((rows & 255) == 0 && cancel && cancel())
                return Status::Canceled;
            auto line = text.sliced(first, i - first);
            if (!m_partial.isEmpty()) {
                m_partial += line;
                line = m_partial;
            }
            const bool emptyArray =
                m_closed && !rows && std::all_of(line.begin(), line.end(), [](QChar c) {
                    return c == u' ' || c == u'\r' || c == u'\n' || c == u'\t';
                });
            if (!emptyArray) {
                const auto result = record(line, consume);
                if (result != Status::Ok)
                    return result;
            }
            m_partial.clear();
            first = i + 1;
        }
        m_partial += text.sliced(first);
        return Status::Ok;
    }

    const F m_format;
    QString m_partial;
    QStringList m_fields;
    JsonBudget m_budget;
    bool m_quoted = false, m_skipLf = false, m_escape = false;
    bool m_started = false, m_closed = false, m_objects = true, m_table;
    int m_depth = 0;
};

class Writer {
public:
    Writer(QFile &file, F target, const ConversionOptions &options, const QStringList &headers)
        : m_file(file)
        , m_target(target)
        , m_options(options)
        , m_headers(headers)
    {
    }

    ~Writer()
    {
        if (m_created && !m_verified)
            m_file.remove();
    }

    bool append(const QJsonObject &row, const QStringList &fields)
    {
        if (delimited(m_target)) {
            const auto sep = m_target == F::Csv ? ',' : '\t';
            if (!m_rows && !appendColumns(m_buffer, m_headers, sep))
                return false;
            if (!fields.isEmpty()) {
                if (!appendColumns(m_buffer, fields, sep))
                    return false;
            } else if (!appendColumns(m_buffer, m_headers, sep, &row)) {
                return false;
            }
        } else {
            if (m_target == F::Json)
                m_buffer += m_rows ? ',' : '[';
            if (!fields.isEmpty()) {
                appendJson(fields);
            } else {
                const auto json = QJsonValue(row).toJson(QJsonValue::JsonFormat::Compact);
                if (QJsonValue::fromJson(json) != row) {
                    error = E::Validation;
                    return false;
                }
                m_buffer += json;
            }
            if (m_target == F::Jsonl)
                m_buffer += '\n';
        }
        ++m_rows;
        return m_buffer.size() < blockSize || flush();
    }

    E finish(const CancelCheck &cancel, ScanProgress &progress)
    {
        if (!m_rows)
            return E::DataMapping;
        if (m_target == F::Json)
            m_buffer += ']';
        if (!m_buffer.isEmpty() && !flush())
            return error;
        if (!m_file.flush())
            return E::Write;
        m_file.close();
        if (!m_file.open(QIODevice::ReadOnly) || m_file.size() != m_written)
            return E::Validation;
        // Reparse the actual staged bytes under the same row, column and JSON budgets.
        // The running digest substitutes for keeping a second whole file in memory.
        // A staged JSON file needs validation, but no new list of exportable columns.
        Reader check(m_target, false);
        QCryptographicHash saved(QCryptographicHash::Sha256);
        // A delimited source is projected to JSON strings. Validate the decoded
        // cells in original column order, including empties and leading zeroes.
        QCryptographicHash decoded(QCryptographicHash::Sha256);
        Consumer verify;
        if (!m_keys.isEmpty()) {
            verify = [&](const QJsonObject &row, const QStringList &) {
                if (row.size() != m_headers.size())
                    return false;
                for (const auto &name : m_headers) {
                    auto value = row.value(name);
                    if (!value.isString())
                        return false;
                    addCell(decoded, value.toString());
                }
                return true;
            };
        }
        const auto result = check.scan(m_file, cancel, verify, &saved, &progress);
        if (result == Status::Canceled)
            return E::None;
        if (result != Status::Ok || check.rows != m_rows || saved.result() != m_digest.result()
            || (verify && decoded.result() != m_cells.result()))
            return E::Validation;
        m_verified = true;
        return E::None;
    }

    E error = E::DataMapping;

private:
    struct Key {
        qsizetype index;
        QByteArray prefix;
    };

    static void addCell(QCryptographicHash &hash, const QString &value)
    {
        const qsizetype length = value.size() * qsizetype(sizeof(QChar));
        hash.addData(QByteArrayView(reinterpret_cast<const char *>(&length), sizeof(length)));
        hash.addData(QByteArrayView(reinterpret_cast<const char *>(value.constData()), length));
    }

    void appendJson(const QStringList &fields)
    {
        // Match QJsonObject ordering without allocating a tree for every CSV row.
        if (m_keys.isEmpty()) {
            for (qsizetype i = 0; i < m_headers.size(); ++i)
                m_keys.append(
                    { i,
                      QJsonValue(m_headers.at(i)).toJson(QJsonValue::JsonFormat::Compact) + ':' });
            std::sort(m_keys.begin(), m_keys.end(), [this](const Key &a, const Key &b) {
                return m_headers.at(a.index) < m_headers.at(b.index);
            });
        }
        for (const auto &field : fields)
            addCell(m_cells, field);
        char separator = '{';
        for (const auto &key : std::as_const(m_keys)) {
            m_buffer += separator;
            separator = ',';
            m_buffer += key.prefix;
            const auto &text = fields.at(key.index);
            if (std::any_of(text.cbegin(), text.cend(),
                            [](QChar c) { return c.unicode() < 32 || c == u'"' || c == u'\\'; })) {
                m_buffer += QJsonValue(text).toJson(QJsonValue::JsonFormat::Compact);
            } else {
                m_buffer += '"';
                m_buffer += text.toUtf8();
                m_buffer += '"';
            }
        }
        m_buffer += '}';
    }

    bool flush()
    {
        m_utf8 += m_buffer.size();
        if (m_utf8 > maxBytes) {
            error = E::DataLimit;
            return false;
        }
        if (!m_created) {
            if (!m_file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                error = E::Write;
                return false;
            }
            m_created = true;
        }
        const auto enc = m_options.encoding;
        const bool wide = enc == Enc::Utf16LE || enc == Enc::Utf16BE;
        // Each block consists of whole rows, so CRLF cannot be split across writes.
        if (wide || m_options.lineEnding != LineEnding::Automatic) {
            auto text = QString::fromUtf8(m_buffer);
            normalizeLines(text, m_options.lineEnding);
            if (wide) {
                QStringEncoder encoder(enc == Enc::Utf16LE ? QStringConverter::Utf16LE
                                                           : QStringConverter::Utf16BE,
                                       QStringConverter::Flag::Stateless);
                m_buffer = encoder(text);
                if (!m_written)
                    m_buffer.prepend(enc == Enc::Utf16LE ? "\xff\xfe" : "\xfe\xff");
            } else {
                m_buffer = text.toUtf8();
            }
        }
        if (enc == Enc::Utf8Bom && !m_written)
            m_buffer.prepend("\xef\xbb\xbf");
        if (m_written + m_buffer.size() > maxBytes) {
            error = E::DataLimit;
            return false;
        }
        if (m_file.write(m_buffer) != m_buffer.size()) {
            error = E::Write;
            return false;
        }
        m_digest.addData(m_buffer);
        m_written += m_buffer.size();
        m_buffer.resize(0);
        return true;
    }

    QFile &m_file;
    F m_target;
    const ConversionOptions &m_options;
    const QStringList &m_headers;
    QList<Key> m_keys;
    QByteArray m_buffer;
    QCryptographicHash m_digest{ QCryptographicHash::Sha256 };
    QCryptographicHash m_cells{ QCryptographicHash::Sha256 };
    qsizetype m_written = 0, m_utf8 = 0;
    int m_rows = 0;
    bool m_created = false, m_verified = false;
};
} // namespace

std::optional<ImportIssue> inspect(QFile &file, FileSource &source, bool requireTable,
                                   const CancelCheck &canceled)
{
    Reader reader(source.format);
    const auto result = reader.scan(file, canceled);
    source.textEncoding = description(reader.encoding);
    switch (result) {
    case Status::Document:
        return std::nullopt;
    case Status::Canceled:
        return I::Canceled;
    case Status::Read:
        return I::Unreadable;
    case Status::InvalidText:
        return I::InvalidText;
    case Status::InvalidData:
    case Status::Write:
        if (source.format == F::Csv && !requireTable) {
            source.dataOutputs = { F::Csv };
            return I::None;
        }
        return I::InvalidData;
    case Status::Ok:
        break;
    }
    source.dataRecords = reader.lines() ? reader.rows : 0;
    source.dataOutputs = dataTargets(source.format);
    source.dataOutputs.removeIf([&](F target) {
        if (target == source.format)
            return false;
        return target == F::Toml || (target == F::Jsonl && !reader.lines())
               || (delimited(target) && !reader.table());
    });
    return I::None;
}

std::optional<ConversionError> convert(QFile &input, F source, F target, const QString &path,
                                       const ConversionOptions &options,
                                       const CancelCheck &canceled,
                                       const ProgressCallback &progress)
{
    Reader schema(source);
    QCryptographicHash original(QCryptographicHash::Sha256), replay(QCryptographicHash::Sha256);
    const bool collect = !delimited(source) && delimited(target);
    ScanProgress scans{ progress, collect ? 3 : 2 };
    // A JSON object may introduce a new column even in the last row.
    if (collect) {
        const auto status = schema.scan(input, canceled, {}, &original, &scans);
        if (status == Status::Document)
            return std::nullopt;
        if (status == Status::Canceled)
            return E::None;
        if (status == Status::Read)
            return E::Unreadable;
        if (status != Status::Ok)
            return E::UnsupportedSource;
        if (!schema.table())
            return E::DataMapping;
    }
    Reader reader(source);
    QFile stage(path);
    Writer writer(stage, target, options, (collect ? schema : reader).columns.headers);
    const auto result = reader.scan(
        input, canceled,
        [&](const QJsonObject &row, const QStringList &fields) {
            return writer.append(row, fields);
        },
        collect ? &replay : nullptr, &scans);
    if (result == Status::Document)
        return std::nullopt;
    if (result == Status::Canceled)
        return E::None;
    if (result == Status::Read)
        return E::Unreadable;
    if (result == Status::Write)
        return writer.error;
    if (result != Status::Ok)
        return E::UnsupportedSource;
    if (collect && (reader.rows != schema.rows || original.result() != replay.result()))
        return E::SourceChanged;
    return writer.finish(canceled, scans);
}
} // namespace engineer::records
