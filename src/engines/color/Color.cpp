// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Color.h"
#include "color/Protocol.h"
#include "engines/image/ProImaging.h"
#include "platform/FileIdentity.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::StringLiterals;
namespace engineer {
namespace {
using F = FileFormat;
using E = ConversionError;
using colorTool::Error;
bool colorInput(F format)
{
    return format == F::Cube || format == F::Lut3dl || format == F::Spi1d || format == F::Spi3d;
}

E transform(const QStringList &args, const CancelCheck &canceled)
{
    const auto result = runTool(Tool::Color, args, 180000, canceled);
    if (result.status == ToolStatus::Failed) {
        switch (static_cast<Error>(result.exitCode)) {
        case Error::Read:
            return E::Unreadable;
        case Error::Invalid:
            return E::Decode;
        case Error::Unsupported:
            return E::UnsupportedSource;
        case Error::TooLarge:
            return E::LimitExceeded;
        case Error::Verify:
            return E::Validation;
        case Error::Write:
            return E::Write;
        default:
            return E::ToolFailed;
        }
    }
    if (result.status == ToolStatus::Ok && result.output.trimmed() != "verified")
        return E::Validation;
    return toolFailure(result.status);
}
} // namespace

ImportIssue inspectColor(FileSource &source, const CancelCheck &canceled)
{
    using I = ImportIssue;
    if (!colorInput(source.format) || source.format != formatForPath(source.path))
        return I::ContentMismatch;
    if (!toolAvailable(Tool::Color))
        return I::MissingStudio;
    if (source.bytes > colorTool::maxBytes)
        return I::TooLarge;
    const auto result = runTool(Tool::Color, { u"--probe"_s, source.path }, 60000, canceled);
    if (result.status == ToolStatus::Failed) {
        switch (static_cast<Error>(result.exitCode)) {
        case Error::Read:
            return I::Unreadable;
        case Error::Invalid:
            return I::Corrupt;
        case Error::Unsupported:
            return I::UnsupportedColor;
        case Error::TooLarge:
            return I::TooLarge;
        default:
            return I::ToolFailed;
        }
    }
    if (result.status != ToolStatus::Ok)
        return probeFailure(result.status);
    const auto object = QJsonDocument::fromJson(result.output).object();
    source.lutDimensions = object.value("dimensions"_L1).toInt();
    source.lutSize = object.value("size"_L1).toInt();
    source.lutUnitDomain = object.value("unit"_L1).toBool();
    source.lutNormalized = object.value("normalized"_L1).toBool();
    const int dim = source.lutDimensions;
    if ((dim != 1 && dim != 3) || source.lutSize < 2
        || source.lutSize > (dim == 1 ? colorTool::maxRamp : colorTool::maxAxis))
        return I::ToolFailed;
    return I::None;
}

QList<F> colorTargets(const FileSource &source)
{
    return toolAvailable(Tool::Color) ? colorTargetsForLut(source) : QList<F>{};
}

QList<F> colorTargetsForLut(const FileSource &source)
{
    if (!colorInput(source.format))
        return {};
    QList<F> result{ F::Cube };
    if (source.lutDimensions != 3 && (source.format == F::Spi1d || source.format == F::Cube))
        result << F::Spi1d;
    if (source.lutDimensions != 1 && source.format != F::Spi1d && source.lutUnitDomain) {
        result << F::Spi3d;
        if (source.lutNormalized)
            result << F::Lut3dl << F::HaldPng;
    }
    if (!result.contains(source.format))
        result << source.format;
    return result;
}

E convertColor(const FileSource &source, F target, const QString &stage,
               const CancelCheck &canceled)
{
    if (formatForPath(source.path) != source.format || !colorInput(source.format))
        return E::UnsupportedSource;
    if (target == source.format || !colorTargets(source).contains(target))
        return E::UnsupportedTarget;
    return transform({ u"--convert"_s, source.path, stage }, canceled);
}

bool supportsImageLut(F target)
{
    return target == F::Jpeg || target == F::Bmp || target == F::WebP || target == F::Ico
           || target == F::Png || target == F::Tiff || target == F::Png16 || target == F::Tiff16;
}

E applyImageLut(const FileSource &source, F target, const QString &stage, const QString &lutPath,
                const CancelCheck &canceled, const ConversionOptions &options)
{
    if (categoryOf(source.format) != Category::Image || !colorInput(formatForPath(lutPath)))
        return E::UnsupportedSource;
    if (!supportsImageLut(target))
        return E::UnsupportedTarget;
    if (!toolAvailable(Tool::Color))
        return E::MissingTool;
    QFile lut(lutPath);
    const QFileInfo info(lutPath);
    if (!info.isAbsolute() || !info.isFile() || !lut.open(QIODevice::ReadOnly))
        return E::Unreadable;
    const auto size = lut.size();
    const auto modified = info.lastModified().toUTC();
    const auto id = fileIdentity(lut, info);
    if (size > colorTool::maxBytes)
        return E::LimitExceeded;
    const auto png = QFileInfo(stage).dir().filePath(u"working.png"_s);
    const auto prepared = convertProImage(source, F::Png16, png, canceled, options);
    if (prepared != E::None || (canceled && canceled()))
        return prepared;
    const auto result = transform(
        { u"--apply"_s, lutPath, png, stage, isPrecisionTarget(target) ? u"16"_s : u"8"_s,
          QString::number(source.dimensions.width()), QString::number(source.dimensions.height()) },
        canceled);
    if (result != E::None || (canceled && canceled()))
        return result;
    QFile check(lutPath);
    const QFileInfo after(lutPath);
    if (!check.open(QIODevice::ReadOnly) || fileIdentity(check, after) != id || check.size() != size
        || after.lastModified().toUTC() != modified)
        return E::SourceChanged;
    return E::None;
}
} // namespace engineer
