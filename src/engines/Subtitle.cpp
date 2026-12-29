// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Subtitle.h"
#include "engines/provideo/ProVideo.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::StringLiterals;

namespace engineer {
QList<FileFormat> subtitleTargets()
{
    using F = FileFormat;
    return { F::Srt, F::Vtt, F::Ass, F::Ssa, F::Lrc };
}

ImportIssue inspectSubtitle(FileSource &source, const CancelCheck &canceled)
{
    if (source.bytes > 16 * 1024 * 1024)
        return ImportIssue::TooLarge;
    const auto probe = runTool(Tool::Subtitle, { u"--probe"_s, source.path }, 30000, canceled);
    if (probe.status == ToolStatus::Missing)
        return ImportIssue::MissingStudio;
    if (probe.status == ToolStatus::Failed)
        return ImportIssue::UnsupportedSubtitle;
    if (probe.status != ToolStatus::Ok)
        return probeFailure(probe.status);
    const auto json = QJsonDocument::fromJson(probe.output).object();
    source.cueCount = json.value(u"count"_s).toInt();
    source.durationMs = json.value(u"duration"_s).toInteger();
    return source.cueCount > 0 && source.durationMs > 0 ? ImportIssue::None
                                                        : ImportIssue::ToolFailed;
}

ConversionError convertSubtitle(const FileSource &source, FileFormat target, const QString &output,
                                int track, const CancelCheck &canceled)
{
    if (!isSubtitle(target))
        return ConversionError::UnsupportedTarget;
    QString input = source.path;
    if (categoryOf(source.format) == Category::Video) {
        if (track < 0 || track >= source.subtitleStreams.size())
            return ConversionError::UnsupportedTarget;
        input = QFileInfo(output).dir().filePath(u"track.srt"_s);
        const auto extracted =
            extractSubtitle(source, source.subtitleStreams.at(track), input, canceled);
        if (extracted != ConversionError::None || canceled())
            return extracted;
    } else if (!isSubtitle(source.format))
        return ConversionError::UnsupportedSource;
    const auto result = runTool(Tool::Subtitle, { u"--convert"_s, input, output }, 60000, canceled);
    if (result.status == ToolStatus::Failed) {
        if (result.exitCode == 3)
            return ConversionError::Write;
        if (result.exitCode == 4)
            return ConversionError::LimitExceeded;
        return ConversionError::Validation;
    }
    if (result.status == ToolStatus::Ok && result.output.trimmed() != "verified")
        return ConversionError::Validation;
    return toolFailure(result.status);
}
} // namespace engineer
