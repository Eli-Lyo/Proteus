// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "FileTableModel.h"
#include "engines/FileEngine.h"
#include "platform/OfficeTools.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>

#include <algorithm>

namespace engineer {
namespace {

QString durationText(qint64 ms)
{
    if (!ms)
        return QStringLiteral("—");
    const auto seconds = qMax<qint64>(1, (ms + 500) / 1000);
    return QStringLiteral("%1:%2:%3")
        .arg(seconds / 3600, 2, 10, QChar('0'))
        .arg((seconds / 60) % 60, 2, 10, QChar('0'))
        .arg(seconds % 60, 2, 10, QChar('0'));
}

} // namespace

FileTableModel::FileTableModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

int FileTableModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

int FileTableModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant FileTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || !checkIndex(index, CheckIndexOption::ParentIsInvalid))
        return {};
    const auto &row = m_rows.at(index.row());
    const auto &source = row.source;
    const auto size = source.dimensions;
    if (role == IdRole)
        return row.id;
    if (role == PathRole)
        return source.path;
    if (role == OutputPathRole)
        return row.result.output;
    if (role == StateRole)
        return int(row.result.state);
    if (role == Qt::CheckStateRole && index.column() == Name)
        return row.checked ? Qt::Checked : Qt::Unchecked;
    if (role == Qt::TextAlignmentRole && index.column() != Name)
        return int(Qt::AlignCenter);
    if (role == Qt::ToolTipRole) {
        auto text = QDir::toNativeSeparators(source.path);
        if (source.mismatchedSuffix)
            text += '\n'
                    + tr("The file contents are %1. The extension does not match.")
                          .arg(formatName(source.format));
        if (isRawInput(source.format) && !allowsDng(source))
            text += '\n' + tr("This RAW variant can be developed but cannot be exported to DNG.");
        if (source.iconCount > 1)
            text += '\n' + tr("This icon contains %1 sizes.").arg(source.iconCount);
        if (source.fontOutline != FileFormat::Unknown)
            text += '\n' + tr("Outlines: %1").arg(formatName(source.fontOutline));
        if (!source.textEncoding.isEmpty())
            text += '\n' + source.textEncoding;
        if (source.format == FileFormat::Csv && source.dataOutputs.size() == 1)
            text += '\n' + tr("Data conversion requires unique column names and equal row widths.");
        if (!source.codec.isEmpty()) {
            text += '\n' + source.codec.toUpper();
            if (source.videoStreams)
                text += QStringLiteral(" · %1 × %2").arg(size.width()).arg(size.height());
            if (source.audioStreams)
                text += QStringLiteral(" · ")
                        + tr("%1 Hz · %2 channels")
                              .arg(QLocale().toString(source.sampleRate))
                              .arg(source.channels);
            else if (source.videoStreams)
                text += QStringLiteral(" · ") + tr("No audio");
        }
        if (source.audioBits)
            text += QStringLiteral(" · ") + tr("%1-bit").arg(source.audioBits);
        if (!source.subtitleStreams.isEmpty())
            text += '\n' + tr("Text subtitle tracks: %1").arg(source.subtitleStreams.size());
        if (source.cueCount)
            text += '\n' + tr("Timed captions: %1").arg(source.cueCount);
        if (row.result.state == ConversionState::AlreadyInFolder)
            text += '\n' + tr("Already in the output folder");
        else if (!row.result.output.isEmpty())
            text += '\n'
                    + tr("Saved to %1 in %2 ms")
                          .arg(QDir::toNativeSeparators(row.result.output),
                               QLocale().toString(row.result.elapsedMs));
        if (row.result.state == ConversionState::Succeeded) {
            switch (row.result.office) {
            case OfficeProvider::Microsoft:
                text += '\n' + tr("Converted with Microsoft Office");
                break;
            case OfficeProvider::LibreOffice:
                text += '\n' + tr("Converted with local LibreOffice");
                break;
            case OfficeProvider::None:
                break;
            }
        }
        if (row.result.error != ConversionError::None)
            text += '\n' + errorText(row.result.error);
        return text;
    }
    if (role == SortRole) {
        switch (index.column()) {
        case InputSize:
            return source.bytes;
        case OutputSize:
            return row.result.bytes;
        case Dimensions:
            if (category() == Category::Audio || category() == Category::Video
                || category() == Category::Subtitle)
                return source.durationMs;
            if (category() == Category::Data)
                return source.dataRecords;
            if (category() == Category::Font)
                return source.fontFamily;
            if (category() == Category::Color)
                return qint64(source.lutDimensions) * 1000000 + source.lutSize;
            if (category() == Category::Archive)
                return source.archiveEntries;
            if (category() == Category::Document)
                return qint64(int(documentKind(source.format))) * 100000 + source.pages;
            return qint64(size.width()) * size.height();
        case Status:
            return int(row.result.state) * 2 + int(source.mismatchedSuffix);
        default:
            break;
        }
    }
    if (role != Qt::DisplayRole && role != SortRole)
        return {};
    switch (index.column()) {
    case Name:
        return source.name;
    case Format:
        if (source.format == FileFormat::M4a && source.codec == u"alac")
            return QStringLiteral("ALAC (M4A)");
        if (source.format == FileFormat::Mp4 && source.codec == u"av1")
            return QStringLiteral("AV1 (MP4)");
        return formatName(source.format);
    case Dimensions:
        if (category() == Category::Audio || category() == Category::Video
            || category() == Category::Subtitle)
            return durationText(source.durationMs);
        if (category() == Category::Data)
            return source.dataRecords ? tr("%1 rows").arg(QLocale().toString(source.dataRecords))
                                      : source.textEncoding;
        if (category() == Category::Font)
            return source.fontFamily.isEmpty() ? formatName(source.fontOutline) : source.fontFamily;
        if (category() == Category::Color)
            return QStringLiteral("%1D · %2").arg(source.lutDimensions).arg(source.lutSize);
        if (category() == Category::Archive)
            return QLocale().toString(source.archiveEntries);
        if (source.studioTiff && source.pages > 1)
            return tr("%1 × %2 · %3 pages").arg(size.width()).arg(size.height()).arg(source.pages);
        if (category() == Category::Document) {
            switch (documentKind(source.format)) {
            case DocumentKind::Text:
                return tr("Text document");
            case DocumentKind::Spreadsheet:
                return tr("Spreadsheet");
            case DocumentKind::Presentation:
                return tr("Presentation");
            case DocumentKind::Pdf:
                return source.pages == 1 ? tr("1 page") : tr("%1 pages").arg(source.pages);
            default:
                return {};
            }
        }
        return QStringLiteral("%1 × %2").arg(size.width()).arg(size.height());
    case InputSize:
        return QLocale().formattedDataSize(source.bytes, 1, QLocale::DataSizeSIFormat);
    case OutputSize:
        return row.result.bytes
                   ? QLocale().formattedDataSize(row.result.bytes, 1, QLocale::DataSizeSIFormat)
                   : QStringLiteral("—");
    case Status:
        return statusText(row);
    }
    return {};
}

QString FileTableModel::statusText(const Row &row)
{
    switch (row.result.state) {
    case ConversionState::Queued:
        return tr("Queued");
    case ConversionState::Running:
        return tr("Converting…");
    case ConversionState::Succeeded:
        return tr("Converted");
    case ConversionState::Copied:
        return tr("Copied");
    case ConversionState::AlreadyInFolder:
        return tr("Already in folder");
    case ConversionState::Canceled:
        return tr("Canceled");
    case ConversionState::Failed:
        return errorText(row.result.error);
    case ConversionState::Ready:
        if (row.source.mismatchedSuffix)
            return tr("Extension mismatch");
        return row.source.iconCount > 1 ? tr("Multiple sizes") : tr("Ready");
    }
    return {};
}

QString FileTableModel::errorText(ConversionError error)
{
    switch (error) {
    case ConversionError::UnsupportedTarget:
        return tr("Encoder unavailable");
    case ConversionError::Unreadable:
        return tr("Cannot open source");
    case ConversionError::SourceChanged:
        return tr("Source changed. Remove and add it again.");
    case ConversionError::Decode:
        return tr("Cannot decode image");
    case ConversionError::Destination:
        return tr("Cannot write to the output folder");
    case ConversionError::Encode:
        return tr("Encoding failed");
    case ConversionError::Write:
        return tr("Write failed. Check disk space.");
    case ConversionError::Validation:
        return tr("Output verification failed");
    case ConversionError::Commit:
        return tr("Cannot save the verified file");
    case ConversionError::UnsupportedSource:
        return tr("Unsupported source file");
    case ConversionError::MissingTool:
        return tr("Conversion component unavailable");
    case ConversionError::OfficeUnavailable:
        return tr("Office is busy or unavailable. Check Settings → Office conversion.");
    case ConversionError::OfficeIncompatible:
        return tr("Microsoft Office could not convert this file. Check the document or install LibreOffice.");
    case ConversionError::TimedOut:
        return tr("Conversion timed out");
    case ConversionError::ToolFailed:
        return tr("Conversion failed. Check the source format and contents.");
    case ConversionError::InvalidPages:
        return tr("Check the page numbers and their order.");
    case ConversionError::LimitExceeded:
        return tr("Output too large. Try fewer pages or a lower resolution.");
    case ConversionError::DataMapping:
        return tr("This data cannot be represented in the selected format or exceeds its limits.");
    case ConversionError::DataLimit:
        return tr("The converted data exceeds the size limit.");
    case ConversionError::NoText:
        return tr("No extractable text. Scans require OCR.");
    case ConversionError::ProtectedDocument:
        return tr("Protected document");
    case ConversionError::None:
        return {};
    }
    return {};
}

QVariant FileTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case Name:
        return tr("File name");
    case Format:
        return tr("Format");
    case Dimensions:
        if (category() == Category::Audio || category() == Category::Video
            || category() == Category::Subtitle)
            return tr("Duration");
        if (category() == Category::Data)
            return tr("Rows / encoding");
        if (category() == Category::Document)
            return tr("Document type");
        if (category() == Category::Font)
            return tr("Font family");
        if (category() == Category::Color)
            return tr("LUT size");
        if (category() == Category::Archive)
            return tr("Entries");
        if (category() == Category::Unknown)
            return tr("Details");
        return tr("Dimensions");
    case InputSize:
        return tr("Input size");
    case OutputSize:
        return tr("Output size");
    case Status:
        return tr("Status");
    }
    return {};
}

Qt::ItemFlags FileTableModel::flags(const QModelIndex &index) const
{
    auto flags = QAbstractTableModel::flags(index);
    if (!m_locked && index.isValid() && index.column() == Name)
        flags |= Qt::ItemIsUserCheckable;
    return flags;
}

bool FileTableModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (m_locked || role != Qt::CheckStateRole || !index.isValid() || index.column() != Name
        || !checkIndex(index, CheckIndexOption::ParentIsInvalid)
        || (value.toInt() != Qt::Checked && value.toInt() != Qt::Unchecked))
        return false;
    auto &row = m_rows[index.row()];
    const bool checked = value.toInt() == Qt::Checked;
    if (row.checked == checked)
        return false;
    row.checked = checked;
    m_checked += checked ? 1 : -1;
    emit dataChanged(index, index, { Qt::CheckStateRole });
    emit countsChanged();
    return true;
}

QSet<QString> FileTableModel::identities() const
{
    QSet<QString> result;
    result.reserve(m_rows.size());
    for (const auto &row : m_rows)
        result.insert(row.source.identity);
    return result;
}

Category FileTableModel::category() const
{
    return onlyCsv() ? Category::Document : m_primary;
}

bool FileTableModel::onlyCsv() const
{
    return !m_rows.isEmpty() && m_primary == Category::Unknown;
}

bool FileTableModel::canJoinData() const
{
    return onlyCsv() && std::all_of(m_rows.cbegin(), m_rows.cend(), [](const auto &row) {
               return row.source.dataOutputs.size() > 1;
           });
}

bool FileTableModel::textOptionsFor(FileFormat target) const
{
    if (!supportsTextOptions(target) || !m_checked)
        return false;
    return std::all_of(m_rows.cbegin(), m_rows.cend(), [target](const auto &row) {
        return !row.checked || row.source.format == target
               || (isDataFormat(target) && isDataFormat(row.source.format));
    });
}

bool FileTableModel::needsOfficeApplication() const
{
    if (category() != Category::Document)
        return false;
    QSet<DocumentKind> checked;
    for (const auto &row : m_rows) {
        const auto format = row.source.format;
        if (!row.checked || format == FileFormat::Csv || format == FileFormat::Txt
            || format == FileFormat::Pdf)
            continue;
        const auto kind = documentKind(format);
        if (!checked.contains(kind) && officeTools(kind).isEmpty())
            return true;
        checked.insert(kind);
    }
    return false;
}

QList<FileFormat> FileTableModel::checkedTargets() const
{
    QList<FileFormat> formats;
    bool canExportDng = true, singleFiles = true, allMultiTiff = true, allSubtitles = true;
    for (const auto &row : m_rows) {
        if (!row.checked)
            continue;
        canExportDng &= allowsDng(row.source);
        singleFiles &= row.source.archiveSingleFile;
        allSubtitles &= !row.source.subtitleStreams.isEmpty();
        allMultiTiff &= row.source.studioTiff && row.source.pages > 1;
        if (!formats.contains(row.source.format))
            formats.append(row.source.format);
    }
    auto targets = commonTargets(formats);
    if (targets.isEmpty())
        return {};
    if (category() == Category::Data || formats.contains(FileFormat::Csv)) {
        for (const auto &row : m_rows) {
            if (!row.checked || !isDataFormat(row.source.format))
                continue;
            targets.removeIf([&](FileFormat format) {
                return isDataFormat(format) && !row.source.dataOutputs.contains(format);
            });
        }
    }
    if (category() == Category::Font || category() == Category::Color) {
        // commonTargets checked the tools per format. Only intersect row metadata here.
        for (const auto &row : m_rows) {
            if (!row.checked)
                continue;
            const auto choices = specificTargets(row.source);
            targets.removeIf([&](FileFormat format) { return !choices.contains(format); });
        }
    }
    if (category() == Category::Video && !allSubtitles)
        targets.removeIf([](FileFormat type) { return isSubtitle(type); });
    if (!canExportDng)
        targets.removeAll(FileFormat::Dng);
    if (!singleFiles) {
        targets.removeAll(FileFormat::Gzip);
        targets.removeAll(FileFormat::Xz);
    }
    if (!allMultiTiff)
        targets.removeAll(FileFormat::TiffSplit);
    if (m_checked < 2) {
        targets.removeAll(FileFormat::PdfMerge);
        targets.removeAll(FileFormat::TiffPages);
    }
    return targets;
}

int FileTableModel::checkedCount() const
{
    return m_checked;
}

void FileTableModel::setAllChecked(bool checked)
{
    if (m_locked || m_rows.isEmpty())
        return;
    for (auto &row : m_rows)
        row.checked = checked;
    m_checked = checked ? rowCount() : 0;
    emit dataChanged(index(0, Name), index(rowCount() - 1, Name), { Qt::CheckStateRole });
    emit countsChanged();
}

void FileTableModel::append(const QList<FileSource> &sources)
{
    if (m_locked || sources.isEmpty())
        return;
    const auto previous = category();
    auto primary = m_primary;
    for (const auto &source : sources) {
        const auto suffix = formatForPath(source.path);
        if (categoryOf(source.format) == Category::Unknown
            || (categoryOf(suffix) != categoryOf(source.format)
                && !animationSuffix(source.format, suffix)))
            return;
        if (source.format != FileFormat::Csv && primary == Category::Unknown)
            primary = categoryOf(source.format);
    }
    const auto expected = primary == Category::Unknown ? Category::Document : primary;
    if ((onlyCsv() && !acceptsFormat(expected, FileFormat::Csv))
        || std::any_of(sources.cbegin(), sources.cend(),
                       [&](const auto &s) { return !acceptsFormat(expected, s.format); }))
        return;
    beginInsertRows({}, rowCount(), rowCount() + int(sources.size()) - 1);
    for (const auto &source : sources)
        m_rows.append({ m_nextId++, source, true, {} });
    m_checked += int(sources.size());
    m_primary = primary;
    endInsertRows();
    if (previous != category())
        emit headerDataChanged(Qt::Horizontal, Dimensions, Dimensions);
    emit countsChanged();
}

void FileTableModel::removeChecked()
{
    if (m_locked || !m_checked)
        return;

    const auto previous = category();
    // Work backwards in source order so sorting cannot change which files are removed.
    for (int row = rowCount() - 1; row >= 0 && m_checked; --row) {
        if (!m_rows.at(row).checked)
            continue;
        const int last = row;
        while (row > 0 && m_rows.at(row - 1).checked)
            --row;
        const int count = last - row + 1;
        beginRemoveRows({}, row, last);
        m_rows.remove(row, count);
        m_checked -= count;
        endRemoveRows();
    }
    if (std::none_of(m_rows.cbegin(), m_rows.cend(),
                     [](const auto &row) { return row.source.format != FileFormat::Csv; }))
        m_primary = Category::Unknown;
    if (previous != category())
        emit headerDataChanged(Qt::Horizontal, Dimensions, Dimensions);
    emit countsChanged();
}

void FileTableModel::clear()
{
    if (m_locked)
        return;
    beginResetModel();
    m_rows.clear();
    m_primary = Category::Unknown;
    m_checked = 0;
    endResetModel();
    emit countsChanged();
}

FileTableModel::Plan FileTableModel::plan(FileFormat target, bool reencode, bool adjustHdr) const
{
    Plan result;
    DocumentKind first = DocumentKind::Unknown;
    for (const auto &row : m_rows) {
        if (!row.checked)
            continue;
        result.hasHdr |= row.source.hdrImage;
        result.hasPdf |= row.source.format == FileFormat::Pdf;
        if (!row.source.subtitleStreams.isEmpty()) {
            const int count = int(row.source.subtitleStreams.size());
            result.tracks = result.tracks ? qMin(count, result.tracks) : count;
        }
        if (row.source.studioTiff && row.source.pages > 1)
            result.tiffPages =
                result.tiffPages ? qMin(result.tiffPages, row.source.pages) : row.source.pages;
        const auto kind = documentKind(row.source.format);
        if (first == DocumentKind::Unknown)
            first = kind;
        result.mixedDocuments |= kind != first;
        if (row.source.format == target && !reencode && !(row.source.hdrImage && adjustHdr)) {
            ++result.copy;
            continue;
        }
        ++result.convert;
        if (row.source.format != target && isDataFormat(row.source.format)
            && isDataFormat(target)) {
            result.tableInput |=
                row.source.format == FileFormat::Csv || row.source.format == FileFormat::Tsv;
            result.tableOutput |= target == FileFormat::Csv || target == FileFormat::Tsv;
            result.structuredInput |= row.source.format == FileFormat::Yaml
                                      || row.source.format == FileFormat::Toml
                                      || row.source.format == FileFormat::Xml;
        }
        result.multipleIcons |= row.source.iconCount > 1;
        result.alpha |= row.source.hasAlphaChannel.value_or(true);
        result.extraStreams |= row.source.extraStreams;
        using F = FileFormat;
        result.stereo |= row.source.channels > 2 && !supportsAudioOptions(target)
                         && !isAnimation(target) && !isSubtitle(target)
                         && target != F::Av1;
        result.layers |= isLayeredInput(row.source.format);
        result.extractPdf |= row.source.format == FileFormat::Pdf && target == FileFormat::Txt;
    }
    return result;
}

ConversionBatch FileTableModel::beginBatch(FileFormat target, const QString &directory)
{
    ConversionBatch batch;
    if (m_locked || !m_checked)
        return batch;
    m_locked = true;
    batch.target = target;
    batch.directory = directory;
    for (auto &row : m_rows) {
        batch.inputPaths.insert(row.source.path);
        if (!row.checked)
            continue;
        row.result = {};
        row.result.state = ConversionState::Queued;
        batch.jobs.append({ row.id, row.source });
    }
    emit dataChanged(index(0, Name), index(rowCount() - 1, Status));
    return batch;
}

void FileTableModel::apply(const ConversionResult &result)
{
    // The source stays in ID order even when the view is sorted by status or size.
    auto it = std::lower_bound(m_rows.begin(), m_rows.end(), result.id,
                               [](const Row &row, quint64 id) { return row.id < id; });
    if (!m_locked || it == m_rows.end() || it->id != result.id)
        return;
    it->result = result;
    const int row = int(it - m_rows.begin());
    emit dataChanged(index(row, Name), index(row, Status));
}

void FileTableModel::finishBatch()
{
    m_locked = false;
    for (auto &row : m_rows) {
        if (row.result.state == ConversionState::Queued
            || row.result.state == ConversionState::Running)
            row.result.state = ConversionState::Canceled;
    }
    if (!m_rows.isEmpty())
        emit dataChanged(index(0, Name), index(rowCount() - 1, Status));
}

void FileTableModel::retranslate()
{
    emit headerDataChanged(Qt::Horizontal, 0, ColumnCount - 1);
    if (!m_rows.isEmpty())
        emit dataChanged(index(0, 0), index(rowCount() - 1, ColumnCount - 1),
                         { Qt::DisplayRole, Qt::ToolTipRole });
}

} // namespace engineer
