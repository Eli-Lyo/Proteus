// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "OutputManager.h"

#include "engines/FileEngine.h"
#include "engines/PageTools.h"
#include "engines/Subtitle.h"
#include "engines/archive/Archive.h"
#include "engines/color/Color.h"
#include "engines/data/DataEngine.h"
#include "engines/document/DocumentEngine.h"
#include "engines/fonts/Fonts.h"
#include "engines/image/ImageReader.h"
#include "engines/image/ProImaging.h"
#include "engines/media/MediaEngine.h"
#include "engines/proaudio/ProAudio.h"
#include "engines/provideo/ProVideo.h"
#include "engines/vector/Vector.h"
#include "platform/FileIdentity.h"
#include "platform/FilePublish.h"
#include <QDirIterator>

#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTemporaryFile>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {

QString cleanStem(const QString &name)
{
    auto stem = QFileInfo(name).completeBaseName();
    if (name.endsWith(u".tar.gz"_s, Qt::CaseInsensitive)
        || name.endsWith(u".tar.xz"_s, Qt::CaseInsensitive))
        stem.chop(4);
    static const QRegularExpression invalid(u"[\\x00-\\x1f<>:\"/\\\\|?*]"_s);
    static const QRegularExpression device(
        u"^(?:CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³])(?:\\.|$)"_s,
        QRegularExpression::CaseInsensitiveOption);
    stem.replace(invalid, u"_"_s);
    // Leave space in the last path component for numbering and a suffix.
    stem.truncate(238);
    while (!stem.isEmpty()
           && (stem.back() == u'.' || stem.back() == u' ' || stem.back().isHighSurrogate()))
        stem.chop(1);
    if (stem.isEmpty())
        return u"file"_s;
    if (device.match(stem).hasMatch())
        stem.prepend(u'_');
    return stem;
}

bool hasIdentity(const QString &path, const QString &identity)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && fileIdentity(file, QFileInfo(file)) == identity;
}

QString copySuffix(const FileSource &source)
{
    return (source.name.endsWith(u".tar.gz"_s, Qt::CaseInsensitive)
            || source.name.endsWith(u".tar.xz"_s, Qt::CaseInsensitive))
               ? source.name.right(6)
               : QFileInfo(source.name).suffix();
}

// Keep the original handle open through verification. No encoder touches the bytes.
ConversionError copyOriginal(QFile &input, QFile &stage, const FileSource &source,
                             const std::atomic_bool &stop, const ProgressCallback &progress)
{
    constexpr qint64 blockSize = 1024 * 1024;
    for (qint64 remaining = source.bytes; remaining > 0 && !stop;) {
        const auto block = input.read(qMin(remaining, blockSize));
        if (block.isEmpty())
            return ConversionError::Unreadable;
        if (stage.write(block) != block.size())
            return ConversionError::Write;
        remaining -= block.size();
        if (progress)
            progress(int(50.0 * double(source.bytes - remaining) / double(source.bytes)));
    }
    if (!matchesSnapshot(input, source))
        return ConversionError::SourceChanged;
    return ConversionError::None;
}

ConversionError verifyCopy(QFile &input, const QString &path, const FileSource &source,
                           const std::atomic_bool &stop, const ProgressCallback &progress)
{
    if (!input.seek(0))
        return ConversionError::Unreadable;
    QFile copy(path);
    if (!copy.open(QIODevice::ReadOnly) || copy.size() != source.bytes)
        return ConversionError::Validation;
    for (qint64 remaining = source.bytes; remaining > 0 && !stop;) {
        const auto block = input.read(qMin<qint64>(remaining, 1024 * 1024));
        if (block.isEmpty())
            return ConversionError::Unreadable;
        if (copy.read(block.size()) != block)
            return ConversionError::Validation;
        remaining -= block.size();
        if (progress)
            progress(50 + int(49.0 * double(source.bytes - remaining) / double(source.bytes)));
    }
    if (!matchesSnapshot(input, source))
        return ConversionError::SourceChanged;
    if (stop)
        return ConversionError::None;
    // Original orientation tags and icon variants are valid here. The encoder's
    // normalized-orientation and four-size ICO rules only apply to conversions.
    if (categoryOf(source.format) != Category::Image || isProInput(source.format)
        || source.studioTiff) {
        const auto check =
            inspectSource(path, categoryOf(source.format), [&] { return stop.load(); });
        if (stop)
            return ConversionError::None;
        return check.issue == ImportIssue::None && check.source.format == source.format
                   ? ConversionError::None
                   : ConversionError::Validation;
    }
    QImage pixels;
    const auto probe = inspectImage(path, &pixels);
    if (probe.issue != ImportIssue::None || probe.source.format != source.format
        || probe.source.dimensions != source.dimensions
        || probe.source.iconCount != source.iconCount)
        return ConversionError::Validation;
    return ConversionError::None;
}

} // namespace

OutputManager::OutputManager(const ConversionBatch &batch, Encoder encoder)
    : m_options(batch.options)
    , m_combined(isCombined(batch.target) ? batch.jobs : QList<ConversionJob>{})
    , m_directory(batch.directory)
    , m_target(batch.target)
    , m_encode(encoder)
    , m_validDirectory(!batch.directory.trimmed().isEmpty() && QDir(m_directory).isAbsolute()
                       && QDir(m_directory).exists())
{
    for (const auto &path : batch.inputPaths)
        m_reserved.insert(QDir::cleanPath(path).toCaseFolded());
    QSet<FileFormat> inputs;
    for (const auto &job : batch.jobs) {
        m_reserved.insert(QDir::cleanPath(job.source.path).toCaseFolded());
        inputs.insert(job.source.format);
        const auto category = categoryOf(job.source.format);
        if (isDataFormat(job.source.format) && isDataFormat(m_target)
            && !job.source.dataOutputs.contains(m_target))
            m_target = FileFormat::Unknown;
        if (m_options.rewriteText()
            && (!supportsTextOptions(m_target)
                || !(isDataFormat(job.source.format) || job.source.format == FileFormat::Txt)))
            m_target = FileFormat::Unknown;
        if ((category == Category::Font || category == Category::Color)
            && !specificTargets(job.source).contains(m_target))
            m_target = FileFormat::Unknown;
        if (!m_options.lutPath.isEmpty()
            && (category != Category::Image || !supportsImageLut(m_target)))
            m_target = FileFormat::Unknown;
        if (isSubtitle(m_target) && categoryOf(job.source.format) == Category::Video
            && (m_options.subtitleTrack < 0
                || m_options.subtitleTrack >= job.source.subtitleStreams.size()))
            m_target = FileFormat::Unknown;
        if ((m_target == FileFormat::Gzip || m_target == FileFormat::Xz)
            && !job.source.archiveSingleFile)
            m_target = FileFormat::Unknown;
        if (m_target == FileFormat::TiffSplit && (!job.source.studioTiff || job.source.pages < 2))
            m_target = FileFormat::Unknown;
        if (m_target == FileFormat::Dng && !allowsDng(job.source))
            m_target = FileFormat::Unknown;
    }
    // A programmatic batch must satisfy the same one-category, one-target rule as the UI.
    if (!commonTargets(inputs.values()).contains(m_target))
        m_target = FileFormat::Unknown;
}

QString OutputManager::nextPath(const QString &stem, const QString &suffix,
                                const std::atomic_bool &stop)
{
    // A different process may also claim an output after the initial reservation.
    QMutexLocker lock(&m_names);
    auto &counter = m_counters[(stem + u'.' + suffix).toCaseFolded()];
    while (!stop && counter < 1000000) {
        const int n = counter++;
        const auto name = stem + (n ? u" (%1)"_s.arg(n) : QString{})
                          + (suffix.isEmpty() ? QString{} : u'.' + suffix);
        const auto path = QDir(m_directory).absoluteFilePath(name);
        const auto key = path.toCaseFolded();
        if (!m_reserved.contains(key) && !QFileInfo::exists(path)) {
            m_reserved.insert(key);
            return path;
        }
    }
    return {};
}

QString OutputManager::reserveImage(const FileSource &source, const std::atomic_bool &stop)
{
    if (!m_validDirectory || m_target == FileFormat::Unknown)
        return {};
    auto suffix = outputSuffix(m_target);
    if (source.format == m_target && m_options.lutPath.isEmpty()
        && !(source.hdrImage && (m_options.exposure != 0 || m_options.toneMap != 0))) {
        const auto original = copySuffix(source);
        if (formatForSuffix(original) == m_target) {
            if (hasIdentity(QDir(m_directory).absoluteFilePath(source.name), source.identity))
                return {}; // No numbered output is needed for an original already in place.
            suffix = original;
        }
    }
    return nextPath(cleanStem(source.name), suffix, stop);
}

ConversionResult OutputManager::convert(const ConversionJob &job, const std::atomic_bool &stop,
                                        const ProgressCallback &progress)
{
    return convertImpl(job, stop, progress, {});
}

ConversionResult OutputManager::convertImpl(const ConversionJob &job, const std::atomic_bool &stop,
                                            const ProgressCallback &progress,
                                            const QString &reserved)
{
    QElapsedTimer timer;
    timer.start();
    ConversionResult result;
    result.id = job.id;
    result.state = ConversionState::Canceled;
    if (m_sharedResult) {
        result = *m_sharedResult;
        result.id = job.id;
        return result;
    }
    if (!stop) {
        if (!m_validDirectory)
            result.error = ConversionError::Destination;
        else if (pageOperation(job.source.format, m_target)
                 || (categoryOf(job.source.format) == Category::Archive
                     && job.source.format != m_target))
            result.error =
                writeSpecial(m_combined.isEmpty() ? QList<ConversionJob>{ job } : m_combined, stop,
                             result, progress);
        else
            result.error = write(job.source, stop, result, progress, reserved);
        if (result.error != ConversionError::None)
            result.state = ConversionState::Failed;
    }
    result.elapsedMs = timer.elapsed();
    if (isCombined(m_target))
        m_sharedResult = result;
    return result;
}

ConversionError OutputManager::writeSpecial(const QList<ConversionJob> &jobs,
                                            const std::atomic_bool &stop, ConversionResult &result,
                                            const ProgressCallback &progress)
{
    using F = FileFormat;
    using E = ConversionError;
    if (jobs.isEmpty() || m_target == F::Unknown)
        return E::UnsupportedTarget;
    const auto &source = jobs.first().source;
    const bool archive = categoryOf(source.format) == Category::Archive;
    const bool folder = folderOutput(source.format, m_target);
    const auto unchanged = [&] {
        for (const auto &job : jobs) {
            QFile input(job.source.path);
            if (!input.open(QIODevice::ReadOnly) || !matchesSnapshot(input, job.source))
                return false;
        }
        return true;
    };
    for (const auto &job : jobs) {
        const auto suffix = formatForPath(job.source.path);
        if (categoryOf(suffix) != categoryOf(job.source.format)
            || (suffix != job.source.format
                && (categoryOf(suffix) != Category::Image || isProInput(job.source.format))))
            return E::UnsupportedSource;
    }
    if (!unchanged())
        return E::SourceChanged;
    QTemporaryDir work(QDir(m_directory).absoluteFilePath(u".engineer-XXXXXX"_s));
    if (!work.isValid())
        return E::Destination;
    const auto suffix = folder ? QString{} : outputSuffix(m_target);
    const auto stage = work.filePath(folder ? u"pages"_s : u"payload."_s + suffix);
    const auto canceled = [&] { return stop.load(); };
    const auto error = archive ? convertArchive(source, m_target, stage, canceled, progress)
                               : convertPages(jobs, m_target, m_options, stage, canceled, progress);
    if (stop)
        return E::None;
    if (error != E::None)
        return error;
    QFileInfo staged(stage);
    if (staged.isSymLink() || staged.isJunction()
        || (folder ? !staged.isDir() : !staged.isFile() || staged.size() <= 0))
        return E::Validation;
    qint64 bytes = 0;
    if (folder) {
        QDirIterator it(stage,
                        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            if (stop)
                return E::None;
            const auto entry = it.nextFileInfo();
            if (entry.isJunction() || entry.isSymLink() || (!entry.isDir() && !entry.isFile()))
                return E::Validation;
            if (entry.isFile())
                bytes += entry.size();
        }
    } else {
        bytes = staged.size();
    }
    if (!unchanged())
        return E::SourceChanged;
    auto stem = cleanStem(source.name);
    if (folder && !archive)
        stem += m_target == F::Jpeg       ? u" - JPEG"_s
                : m_target == F::PdfSplit ? u" - PDF"_s
                                          : u" - PNG"_s;
    if (isCombined(m_target))
        stem += u" - merged"_s;
    if (m_target == F::PdfExtract)
        stem += u" - pages"_s;
    if ((m_target == F::Gzip || m_target == F::Xz) && !source.archiveMemberName.isEmpty())
        stem = cleanStem(source.archiveMemberName + u".tmp"_s);
    return publish(stage, nextPath(stem, suffix, stop), stem, suffix, bytes, false, stop, result);
}

ConversionError OutputManager::write(const FileSource &source, const std::atomic_bool &stop,
                                     ConversionResult &result, const ProgressCallback &progress,
                                     const QString &reserved)
{
    const auto category = categoryOf(source.format);
    const auto suffixFormat = formatForPath(source.path);
    const bool animated = animationSuffix(source.format, suffixFormat);
    if (category == Category::Unknown
        || (!animated
            && (categoryOf(suffixFormat) != category
                || (category != Category::Image && suffixFormat != source.format))))
        return ConversionError::UnsupportedSource;
    const bool data = (isDataFormat(source.format) && isDataFormat(m_target))
                      || (source.format == FileFormat::Txt && m_target == FileFormat::Txt);
    const bool cross = data || category == Category::Vector
                       || (category == Category::Video && isSubtitle(m_target));
    if (m_target == FileFormat::Unknown || (!cross && categoryOf(m_target) != category)
        || (!data && category == Category::Document
            && !documentTargets(source.format).contains(m_target)))
        return ConversionError::UnsupportedTarget;
    // DNG is the only RAW destination. Never create camera-native files or
    // wrap developed pixels as sensor data, even for programmatic batches.
    if (isProInput(m_target) && !isStudioFormat(m_target)
        && (m_target != FileFormat::Dng || !allowsDng(source) || suffixFormat != source.format))
        return ConversionError::UnsupportedTarget;
    const bool lut = !m_options.lutPath.isEmpty();
    const bool adjustHdr = source.hdrImage && (m_options.exposure != 0 || m_options.toneMap != 0);
    const bool pro = lut || adjustHdr || isProInput(source.format) || source.studioTiff
                     || isPrecisionTarget(m_target) || isStudioFormat(m_target)
                     || m_target == FileFormat::Tiff32;
    const bool advancedAudio = category == Category::Audio && toolAvailable(Tool::ProAudio);
    const bool advancedVideo = category == Category::Video && toolAvailable(Tool::ProVideo);
    const bool tune =
        supportsAudioOptions(m_target) && (m_options.audioRate || m_options.audioBits);
    if (tune && !advancedAudio)
        return ConversionError::MissingTool;
    const bool copying =
        source.format == m_target && !tune && !lut && !adjustHdr && !m_options.rewriteText();
    QFile input(source.path);
    auto suffix = outputSuffix(m_target);
    if (copying || pro || category != Category::Image) {
        if (!input.open(QIODevice::ReadOnly))
            return ConversionError::Unreadable;
        if (!matchesSnapshot(input, source))
            return ConversionError::SourceChanged;
    }
    if (copying) {
        const auto originalSuffix = copySuffix(source);
        if (formatForSuffix(originalSuffix) == m_target || animated) {
            suffix = originalSuffix;
            const auto existing = QDir(m_directory).absoluteFilePath(source.name);
            if (hasIdentity(existing, source.identity)) {
                result.state = ConversionState::AlreadyInFolder;
                result.output = existing;
                result.bytes = source.bytes;
                return ConversionError::None;
            }
        }
    }
    const auto stem = cleanStem(source.name);
    auto path = reserved.isEmpty() ? nextPath(stem, suffix, stop) : reserved;
    if (path.isEmpty())
        return stop ? ConversionError::None : ConversionError::Commit;
    if (!copying && (pro || category != Category::Image)) {
        QTemporaryDir work(QDir(m_directory).absoluteFilePath(u".engineer-XXXXXX"_s));
        if (!work.isValid())
            return ConversionError::Destination;
        const auto stage = work.filePath(u"payload."_s + suffix);
        const auto canceled = [&] { return stop.load(); };
        const auto error = [&] {
            if (lut)
                return applyImageLut(source, m_target, stage, m_options.lutPath, canceled,
                                     m_options);
            if (data)
                return convertData(input, source.format, m_target, stage, m_options, canceled,
                                   progress);
            if (category == Category::Color)
                return convertColor(source, m_target, stage, canceled);
            if (category == Category::Font)
                return convertFont(source, m_target, stage, canceled);
            if (pro)
                return convertProImage(source, m_target, stage, canceled, m_options);
            if (category == Category::Vector)
                return convertVector(source, m_target, stage, canceled, m_options);
            if (isSubtitle(m_target))
                return convertSubtitle(source, m_target, stage, m_options.subtitleTrack, canceled);
            if (category == Category::Document)
                return convertDocument(source, m_target, stage, canceled, &result.office);
            if (advancedAudio)
                return convertProAudio(source, m_target, stage, m_options, canceled, progress);
            if (advancedVideo)
                return convertProVideo(source, m_target, stage, canceled, progress);
            return convertMedia(source, m_target, stage, canceled, progress);
        }();
        if (stop)
            return ConversionError::None;
        if (error != ConversionError::None)
            return error;
        QFile staged(stage);
        const QFileInfo stagedInfo(stage);
        if (!stagedInfo.isFile() || stagedInfo.isSymLink() || !staged.open(QIODevice::ReadOnly)
            || staged.size() <= 0)
            return ConversionError::Validation;
        const auto identity = fileIdentity(staged, stagedInfo);
        const auto bytes = staged.size();
        staged.close();
        // Studio, vector, subtitle and video helpers already verified the
        // generated output before returning success.
        const bool verified =
            data || pro || category == Category::Vector || category == Category::Color
            || category == Category::Font || isSubtitle(m_target) || advancedVideo
            || (advancedAudio ? validateProAudio(source, m_target, stage, m_options, canceled)
                : category == Category::Document
                    ? inspectSource(stage, category, canceled).issue == ImportIssue::None
                    : validateMedia(source, m_target, stage, canceled));
        if (stop)
            return ConversionError::None;
        if (!verified || !hasIdentity(stage, identity) || QFileInfo(stage).size() != bytes)
            return ConversionError::Validation;
        if (!matchesSnapshot(input, source) || !hasIdentity(source.path, source.identity))
            return ConversionError::SourceChanged;
        return publish(stage, path, stem, suffix, bytes, false, stop, result);
    }
    QString stage, identity;
    qint64 bytes = 0;
    {
        QTemporaryFile file(QDir(m_directory).absoluteFilePath(u".engineer-XXXXXX."_s + suffix));
        if (!file.open())
            return ConversionError::Destination;
        if (copying) {
            const auto error = copyOriginal(input, file, source, stop, progress);
            if (error != ConversionError::None)
                return error;
        } else {
            QImage pixels;
            const auto decoded = inspectImage(source.path, &pixels, &source);
            if (decoded.issue == ImportIssue::Changed)
                return ConversionError::SourceChanged;
            if (decoded.issue == ImportIssue::Unreadable || decoded.issue == ImportIssue::Directory)
                return ConversionError::Unreadable;
            if (decoded.issue != ImportIssue::None || pixels.isNull())
                return ConversionError::Decode;
            // The codec does not report a byte total. Count completed stages:
            // decode, encode, then verify and publish.
            if (progress)
                progress(33);
            if (stop)
                return ConversionError::None;
            if (!encodeImageCancelable(file, pixels, m_target, stop, m_encode) && !stop)
                return file.error() == QFileDevice::NoError ? ConversionError::Encode
                                                            : ConversionError::Write;
        }
        if (stop)
            return ConversionError::None;
        if (!file.flush() || file.error() != QFileDevice::NoError)
            return ConversionError::Write;
        stage = file.fileName();
        identity = fileIdentity(file, QFileInfo(file));
        bytes = file.size();
        // Destroy the temporary device to release its native handle before reopening.
        file.setAutoRemove(false);
    }
    const auto cleanup = qScopeGuard([&] {
        if (!stage.isEmpty() && hasIdentity(stage, identity))
            QFile::remove(stage);
    });
    if (stop)
        return ConversionError::None;
    if (copying) {
        const auto error = verifyCopy(input, stage, source, stop, progress);
        if (error != ConversionError::None)
            return error;
    } else {
        if (progress)
            progress(66);
        if (stop)
            return ConversionError::None;
        if (!validateImage(stage, m_target, source.dimensions))
            return ConversionError::Validation;
    }
    if (bytes <= 0 || QFileInfo(stage).size() != bytes || !hasIdentity(stage, identity))
        return ConversionError::Validation;

    const auto committed = publish(stage, path, stem, suffix, bytes, copying, stop, result);
    if (!result.output.isEmpty())
        stage.clear();
    return committed;
}

ConversionError OutputManager::publish(const QString &stage, QString path, const QString &stem,
                                       const QString &suffix, qint64 bytes, bool copying,
                                       const std::atomic_bool &stop, ConversionResult &result)
{
    while (!stop && !path.isEmpty()) {
        switch (publishNewFile(stage, path)) {
        case PublishResult::Success:
            result.state = copying ? ConversionState::Copied : ConversionState::Succeeded;
            result.output = path;
            result.bytes = bytes;
            return ConversionError::None;
        case PublishResult::Conflict:
            path = nextPath(stem, suffix, stop);
            break;
        case PublishResult::Failure:
            return ConversionError::Commit;
        }
    }
    return stop ? ConversionError::None : ConversionError::Commit;
}

} // namespace engineer
