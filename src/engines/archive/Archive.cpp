// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Archive.h"
#include "Protocol.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {
using F = FileFormat;
using archiveTool::Error;

QString token(F format)
{
    switch (format) {
    case F::Zip:
        return u"zip"_s;
    case F::SevenZip:
        return u"7z"_s;
    case F::Tar:
        return u"tar"_s;
    case F::TarGz:
        return u"tar.gz"_s;
    case F::TarXz:
        return u"tar.xz"_s;
    case F::Rar:
        return u"rar"_s;
    case F::Gzip:
        return u"gz"_s;
    case F::Xz:
        return u"xz"_s;
    case F::Extract:
        return u"extract"_s;
    default:
        return {};
    }
}

} // namespace

ImportIssue inspectArchive(FileSource &source, const CancelCheck &canceled)
{
    if (source.bytes > archiveTool::maxEncoded)
        return ImportIssue::TooLarge;
    const auto kind = token(source.format);
    if (kind.isEmpty() || source.format == F::Extract
        || formatForPath(source.path) != source.format)
        return ImportIssue::Unsupported;
    const auto result =
        runTool(Tool::Archive, { u"--probe"_s, source.path, kind }, 60000, canceled);
    if (result.status == ToolStatus::Failed) {
        switch (static_cast<Error>(result.exitCode)) {
        case Error::Read:
            return ImportIssue::Unreadable;
        case Error::Corrupt:
            return ImportIssue::Corrupt;
        case Error::Mismatch:
            return ImportIssue::ContentMismatch;
        case Error::Limit:
            return ImportIssue::TooLarge;
        case Error::Unsupported:
            return ImportIssue::UnsupportedArchive;
        default:
            break;
        }
    }
    if (result.status != ToolStatus::Ok)
        return probeFailure(result.status);
    const auto json = QJsonDocument::fromJson(result.output).object();
    const int count = json.value("entries"_L1).toInt(-1);
    const auto name = json.value("single"_L1).toString();
    if (count < 0 || count > archiveTool::maxEntries || !json.value("single"_L1).isString()
        || (!name.isEmpty() && (count != 1 || QFileInfo(name).fileName() != name)))
        return ImportIssue::ToolFailed;
    source.archiveEntries = count;
    source.archiveSingleFile = !name.isEmpty();
    source.archiveMemberName = name;
    return ImportIssue::None;
}

ConversionError convertArchive(const FileSource &source, F target, const QString &stage,
                               const CancelCheck &canceled, const ProgressCallback &progress)
{
    const auto from = token(source.format), to = token(target);
    if (from.isEmpty() || source.format == F::Extract
        || formatForPath(source.path) != source.format)
        return ConversionError::UnsupportedSource;
    if (to.isEmpty() || target == F::Rar || target == source.format
        || ((target == F::Gzip || target == F::Xz) && !source.archiveSingleFile))
        return ConversionError::UnsupportedTarget;
    if (progress)
        progress(1);
    QByteArray pending;
    bool verified = false;
    const auto sink = [&](const QByteArray &bytes) {
        pending += bytes;
        while (true) {
            const auto end = pending.indexOf('\n');
            if (end < 0)
                break;
            const auto line = pending.left(end).trimmed();
            pending.remove(0, end + 1);
            if (line == "verified")
                verified = true;
            else if (progress && line.startsWith("progress=")) {
                const int percent = line.mid(9).toInt();
                if (percent > 1 && percent <= 90)
                    progress(percent);
            }
        }
        if (pending.size() > 4096)
            pending.clear();
    };
    const auto result = runTool(Tool::Archive, { u"--convert"_s, source.path, from, to, stage },
                                600000, canceled, sink);
    if (result.status == ToolStatus::Failed) {
        switch (static_cast<Error>(result.exitCode)) {
        case Error::Write:
            return ConversionError::Write;
        case Error::Read:
            return ConversionError::Unreadable;
        case Error::Verify:
            return ConversionError::Validation;
        case Error::Unsupported:
        case Error::Corrupt:
        case Error::Limit:
        case Error::Mismatch:
            return ConversionError::ToolFailed;
        default:
            break;
        }
    }
    if (result.status != ToolStatus::Ok)
        return toolFailure(result.status);
    const QFileInfo info(stage);
    if (!verified || info.isSymLink()
        || (target == F::Extract ? !info.isDir() : !info.isFile() || info.size() <= 0))
        return ConversionError::Validation;
    if (progress)
        progress(99);
    return ConversionError::None;
}

} // namespace engineer
