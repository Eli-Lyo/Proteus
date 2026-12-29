// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "PageTools.h"
#include "engines/FileEngine.h"
#include "engines/image/ImageReader.h"
#include "engines/image/ProImaging.h"
#include <QColorSpace>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::StringLiterals;

namespace engineer {
using F = FileFormat;
using E = ConversionError;

bool pageOperation(F input, F target)
{
    return (categoryOf(input) == Category::Image
            && (target == F::Pdf || target == F::PdfMerge || target == F::TiffPages
                || target == F::TiffSplit))
           || (input == F::Pdf
               && (isPdfOperation(target) || target == F::Png || target == F::Jpeg));
}

bool folderOutput(F input, F target)
{
    return target == F::Extract || target == F::PdfSplit || target == F::TiffSplit
           || (input == F::Pdf && (target == F::Png || target == F::Jpeg));
}

static E normalizeImage(const FileSource &src, const QString &png, const ConversionOptions &options,
                        const CancelCheck &canceled)
{
    if (isProInput(src.format) || src.studioTiff)
        return convertProImage(src, F::Png16, png, canceled, options);
    QImage pixels;
    const auto read = inspectImage(src.path, &pixels, &src);
    if (read.issue == ImportIssue::Changed)
        return E::SourceChanged;
    if (read.issue != ImportIssue::None || pixels.isNull())
        return E::Decode;
    QFile out(png);
    // The PDF worker paints onto a white sRGB page. Normalize tagged images
    // before embedding them, while TIFF pages can retain their own profiles.
    if (options.profile == u"srgb" && pixels.colorSpace().isValid()) {
        pixels.convertToColorSpace(QColorSpace::SRgb);
        if (pixels.isNull())
            return E::Decode;
    }
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly) || !pixels.save(&out, "PNG")
        || !out.flush())
        return E::Write;
    return E::None;
}

E convertPages(const QList<ConversionJob> &jobs, F target, const ConversionOptions &options,
               const QString &stage, const CancelCheck &canceled, const ProgressCallback &progress)
{
    if (jobs.isEmpty() || jobs.size() > (target == F::TiffPages ? 1024 : 10000))
        return E::LimitExceeded;
    const auto input = jobs.first().source.format;
    const bool images = categoryOf(input) == Category::Image;
    const bool studio = target == F::TiffPages || target == F::TiffSplit;
    const auto action = target == F::TiffSplit    ? u"split-tiff"_s
                        : target == F::TiffPages  ? u"join-tiff"_s
                        : images                  ? u"images"_s
                        : target == F::Png        ? u"png"_s
                        : target == F::Jpeg       ? u"jpeg"_s
                        : target == F::PdfSplit   ? u"split"_s
                        : target == F::PdfExtract ? u"extract"_s
                                                  : u"merge"_s;
    const QDir temp = QFileInfo(stage).dir();
    QJsonArray paths;
    qint64 pixels = 0;
    for (const auto &job : jobs) {
        if (canceled())
            return E::None;
        const auto &source = job.source;
        if (!pageOperation(source.format, target) || categoryOf(source.format) != categoryOf(input))
            return E::UnsupportedTarget;
        if (images && target != F::TiffSplit) {
            pixels += qint64(source.dimensions.width()) * source.dimensions.height();
            if (pixels > 67108864LL)
                return E::LimitExceeded;
            const auto png = temp.filePath(u"image-%1.png"_s.arg(paths.size()));
            auto pageOptions = options;
            if (!studio)
                pageOptions.profile = u"srgb"_s;
            auto err = normalizeImage(source, png, pageOptions, canceled);
            if (err != E::None)
                return err;
            paths.append(png);
        } else {
            paths.append(source.path);
        }
        if (progress)
            progress(int(50 * paths.size() / jobs.size()));
    }
    if (folderOutput(input, target) && !temp.mkdir(QFileInfo(stage).fileName()))
        return E::Destination;
    const QJsonObject spec{ { u"action"_s, action },
                            { u"output"_s, stage },
                            { u"inputs"_s, paths },
                            { u"range"_s, options.pageRange.trimmed() },
                            { u"dpi"_s, options.dpi } };
    QFile request(temp.filePath(u"pages.json"_s));
    const auto data = QJsonDocument(spec).toJson(QJsonDocument::Compact);
    if (!request.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        || request.write(data) != data.size() || !request.flush())
        return E::Write;
    request.close();
    auto result = runTool(studio ? Tool::ProImaging : Tool::Pdf, { u"--job"_s, request.fileName() },
                          300000, canceled);
    if (canceled())
        return E::None;
    if (result.status == ToolStatus::Failed) {
        if (result.exitCode == 2)
            return E::InvalidPages;
        if (result.exitCode == 3)
            return E::ProtectedDocument;
        if (result.exitCode == 6)
            return E::LimitExceeded;
        if (result.exitCode == 5)
            return E::Validation;
        return E::ToolFailed;
    }
    if (result.status != ToolStatus::Ok)
        return toolFailure(result.status);
    const int count = result.output.trimmed().toInt();
    if (count < 1 || (images && target != F::TiffSplit && paths.size() != count))
        return E::Validation;
    if (folderOutput(input, target)) {
        const auto pages = QDir(stage).entryInfoList(QDir::Files | QDir::Hidden);
        if (pages.size() != count)
            return E::Validation;
        const auto type = target == F::PdfSplit ? F::Pdf : target == F::TiffSplit ? F::Png : target;
        for (const auto &file : pages) {
            if (!file.isFile() || file.isSymLink() || file.size() < 1
                || formatForPath(file.fileName()) != type)
                return E::Validation;
        }
    }
    if (progress)
        progress(98);
    return E::None;
}
} // namespace engineer
