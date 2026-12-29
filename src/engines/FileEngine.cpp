// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "FileEngine.h"

#include "engines/Subtitle.h"
#include "engines/archive/Archive.h"
#include "engines/color/Color.h"
#include "engines/data/DataEngine.h"
#include "engines/document/DocumentEngine.h"
#include "engines/fonts/Fonts.h"
#include "engines/image/ImageEncoder.h"
#include "engines/image/ImageReader.h"
#include "engines/image/ProImaging.h"
#include "engines/media/MediaEngine.h"
#include "engines/proaudio/ProAudio.h"
#include "engines/provideo/ProVideo.h"
#include "engines/vector/Vector.h"
#include "platform/FileIdentity.h"
#include "platform/OfficeTools.h"

#include <QFile>
#include <QFileInfo>

#include <algorithm>

namespace engineer {

bool matchesSnapshot(QFile &input, const FileSource &source)
{
    return input.isOpen() && fileIdentity(input, QFileInfo(input)) == source.identity
           && input.size() == source.bytes
           && input.fileTime(QFileDevice::FileModificationTime).toUTC() == source.modified;
}

FileFormat importFormat(const QString &path, bool animations)
{
    const auto suffix = formatForPath(path);
    if (animations
        && (suffix == FileFormat::Gif || suffix == FileFormat::WebP || suffix == FileFormat::Png))
        return detectAnimation(path, suffix);
    return suffix;
}

Inspection inspectSource(const QString &path, Category allowed, const CancelCheck &canceled,
                         const QSet<QString> &knownFiles, FileFormat classified)
{
    const QFileInfo info(path);
    FileSource source;
    source.name = info.fileName();
    source.path = info.absoluteFilePath();
    const auto suffix = formatForPath(path);
    const bool mayAnimate =
        suffix == FileFormat::Gif || suffix == FileFormat::WebP || suffix == FileFormat::Png;
    source.format = suffix;
    if (mayAnimate) {
        if (classified == suffix || animationSuffix(classified, suffix))
            source.format = classified;
        else if (toolAvailable(Tool::ProVideo))
            source.format = detectAnimation(path, suffix);
    }
    const auto category = categoryOf(source.format);
    if (canceled && canceled())
        return { source, ImportIssue::Canceled };
    if (info.isDir())
        return { source, ImportIssue::Directory };
    if (category == Category::Unknown)
        return { source, ImportIssue::UnknownSuffix };
    if (allowed != Category::Unknown && !acceptsFormat(allowed, source.format))
        return { source, ImportIssue::OtherCategory };
    const bool studioTiff = source.format == FileFormat::Tiff && toolAvailable(Tool::ProImaging);
    if (category == Category::Image && !isProInput(source.format) && !studioTiff) {
        auto result = inspectImage(source.path);
        if (result.issue == ImportIssue::None && knownFiles.contains(result.source.identity))
            result.issue = ImportIssue::Duplicate;
        return result;
    }

    QFile file(source.path);
    if (!info.isFile() || !file.open(QIODevice::ReadOnly))
        return { source, ImportIssue::Unreadable };
    source.identity = fileIdentity(file, info);
    // Skip a repeated file (including a hard link) before launching any helper.
    if (knownFiles.contains(source.identity))
        return { source, ImportIssue::Duplicate };
    source.bytes = file.size();
    source.modified = file.fileTime(QFileDevice::FileModificationTime).toUTC();
    if (source.bytes <= 0)
        return { source, ImportIssue::Corrupt };
    const bool proAudio = category == Category::Audio && toolAvailable(Tool::ProAudio);
    const bool proVideo = category == Category::Video && toolAvailable(Tool::ProVideo);
    if (isProAudio(source.format) && !proAudio)
        return { source, ImportIssue::MissingStudio };
    if (isProVideo(source.format) && !proVideo)
        return { source, ImportIssue::MissingStudio };
    auto issue = proAudio                         ? inspectProAudio(file, source, canceled)
                 : proVideo                       ? inspectProVideo(file, source, canceled)
                 : category == Category::Font     ? inspectFont(source, canceled)
                 : category == Category::Color    ? inspectColor(source, canceled)
                 : category == Category::Subtitle ? inspectSubtitle(source, canceled)
                 : category == Category::Vector   ? inspectVector(source, canceled)
                 : category == Category::Archive  ? inspectArchive(source, canceled)
                 : category == Category::Image    ? inspectProImage(source, canceled)
                 : isDataFormat(source.format) || source.format == FileFormat::Txt
                     ? inspectData(file, source, allowed == Category::Data, canceled)
                 : category == Category::Document ? inspectDocument(file, source, canceled)
                                                  : inspectMedia(file, source, canceled);
    if (studioTiff && issue != ImportIssue::None && issue != ImportIssue::Canceled) {
        auto fallback = inspectImage(source.path);
        if (fallback.issue == ImportIssue::None && fallback.source.identity == source.identity)
            return fallback;
    }
    if (issue == ImportIssue::None) {
        QFile after(source.path);
        if (!after.open(QIODevice::ReadOnly) || !matchesSnapshot(after, source))
            issue = ImportIssue::Changed;
        else if (!proAudio && !proVideo
                 && (category == Category::Audio || category == Category::Video)
                 && !toolAvailable(Tool::Transcode))
            issue = ImportIssue::MissingTool;
    }
    return { std::move(source), issue };
}

QList<FileFormat> targetsFor(FileFormat input)
{
    using F = FileFormat;
    const auto category = categoryOf(input);
    switch (category) {
    case Category::Image: {
        if (isPrecisionTarget(input) || input == F::Tiff32 || input == F::TiffPages
            || input == F::TiffSplit)
            return {};
        auto result = imageTargets();
        if (toolAvailable(Tool::ProImaging)) {
            result << F::Png16 << F::Tiff16 << F::Exr << F::Hdr << F::Pfm << F::Jp2 << F::J2k
                   << F::Tga << F::Icns << F::Tiff32 << F::BigTiff << F::TiffPages;
            if (input == F::Tiff || input == F::BigTiff)
                result << F::TiffSplit;
            if (isRawInput(input))
                result.append(FileFormat::Dng);
        } else if (isProInput(input)) {
            return {};
        }
        if (toolAvailable(Tool::Pdf))
            result << F::Pdf << F::PdfMerge;
        return result;
    }
    case Category::Data:
        return dataTargets(input);
    case Category::Archive:
        if (!toolAvailable(Tool::Archive) || input == F::Extract)
            return {};
        return { F::Extract, F::Zip, F::SevenZip, F::Tar, F::TarGz, F::TarXz, F::Gzip, F::Xz };
    case Category::Audio:
        if (toolAvailable(Tool::ProAudio))
            return proAudioTargets();
        return isProAudio(input) ? QList<F>{} : mediaTargets(category);
    case Category::Video:
        if (toolAvailable(Tool::ProVideo))
            return proVideoTargets() + subtitleTargets();
        return isProVideo(input) ? QList<F>{} : mediaTargets(category);
    case Category::Subtitle:
        return toolAvailable(Tool::Subtitle) ? subtitleTargets() : QList<F>{};
    case Category::Font:
        return fontTargets(input);
    case Category::Color: {
        FileSource source;
        source.format = input;
        return colorTargets(source);
    }
    case Category::Vector:
        return toolAvailable(Tool::Vector) ? vectorTargets(input) : QList<F>{};
    case Category::Document: {
        if (input == FileFormat::Pdf && !toolAvailable(Tool::Pdf))
            return {};
        if (input == F::Csv) {
            auto result = dataTargets(input);
            if (!officeTools(documentKind(input)).isEmpty()) {
                auto office = documentTargets(input);
                office.removeAll(F::Csv);
                if (!toolAvailable(Tool::Pdf))
                    office.removeAll(F::Pdf);
                result.append(office);
            }
            return result;
        }
        if (input != FileFormat::Pdf && officeTools(documentKind(input)).isEmpty())
            return { input };
        auto choices = documentTargets(input);
        if (!toolAvailable(Tool::Pdf))
            choices.removeAll(FileFormat::Pdf);
        return choices;
    }
    default:
        return {};
    }
}

QList<FileFormat> specificTargets(const FileSource &source)
{
    return categoryOf(source.format) == Category::Font ? fontTargetsForOutline(source)
                                                       : colorTargetsForLut(source);
}

QList<FileFormat> commonTargets(const QList<FileFormat> &inputs)
{
    if (inputs.isEmpty())
        return {};
    auto result = targetsFor(inputs.first());
    const bool data = std::all_of(inputs.cbegin(), inputs.cend(), isDataFormat);
    for (qsizetype i = 1; i < inputs.size() && !result.isEmpty(); ++i) {
        if (!data && categoryOf(inputs.first()) != categoryOf(inputs.at(i)))
            return {};
        const auto other = targetsFor(inputs.at(i));
        result.removeIf([&](FileFormat format) { return !other.contains(format); });
    }
    return result;
}

} // namespace engineer
