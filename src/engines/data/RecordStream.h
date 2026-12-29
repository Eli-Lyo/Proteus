// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "DataEngine.h"

#include <QJsonValue>
#include <QSet>

namespace engineer::records {

// Shared with the in-memory readers used by hierarchical conversions.
constexpr qsizetype maxBytes = 32 * 1024 * 1024;
constexpr qsizetype maxRows = 100000;
constexpr qsizetype maxColumns = 4096;
constexpr qsizetype maxValues = 500000;
constexpr int maxDepth = 64;
constexpr qsizetype blockSize = 64 * 1024;

TextEncoding detect(const QByteArray &bytes);
QString description(TextEncoding encoding);
void normalizeLines(QString &text, LineEnding mode);

struct JsonBudget {
    // One key and one value per cell, one object per row and one outer array.
    qsizetype tokens = maxValues * 2 + maxRows + 1;
    qsizetype values = maxValues;
};

bool readJson(QByteArrayView bytes, JsonBudget &budget, QJsonValue &value, int outerDepth = 0);
bool tableText(QStringView text);
bool readTableRow(QStringView &input, QChar delimiter, QStringList &headers, qsizetype &headerBytes,
                  qsizetype rowCount, QStringList *fields);

struct Columns {
    QSet<QString> names;
    QStringList headers;
    qsizetype headerBytes = 0;
    bool include(const QJsonObject &row, qsizetype rows);
};

bool appendColumns(QByteArray &out, const QStringList &headers, char delimiter,
                   const QJsonObject *row = nullptr);

// std::nullopt selects the original document parser for a non-array JSON root.
std::optional<ImportIssue> inspect(QFile &file, FileSource &source, bool requireTable,
                                   const CancelCheck &canceled);
std::optional<ConversionError> convert(QFile &input, FileFormat source, FileFormat target,
                                       const QString &path, const ConversionOptions &options,
                                       const CancelCheck &canceled,
                                       const ProgressCallback &progress);

constexpr bool streamable(FileFormat format)
{
    using F = FileFormat;
    return format == F::Csv || format == F::Tsv || format == F::Json || format == F::Jsonl;
}
} // namespace engineer::records
