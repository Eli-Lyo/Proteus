// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ProImaging.h"

#include "Codecs.h"
#include "ProProtocol.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>

using namespace Qt::StringLiterals;

namespace engineer {

ImportIssue inspectProImage(FileSource &source, const CancelCheck &canceled)
{
    if (source.bytes > kMaxEncodedBytes)
        return ImportIssue::TooLarge;
    const auto result = runTool(Tool::ProImaging, { u"--probe"_s, source.path }, 30000, canceled);
    if (result.status == ToolStatus::Missing)
        return ImportIssue::MissingStudio;
    if (result.status == ToolStatus::Failed) {
        switch (static_cast<pro::Error>(result.exitCode)) {
        case pro::Error::NoComposite:
            return ImportIssue::MissingComposite;
        case pro::Error::Unsupported:
            return ImportIssue::UnsupportedProImage;
        case pro::Error::TooLarge:
            return ImportIssue::TooLarge;
        case pro::Error::Invalid:
            return ImportIssue::Corrupt;
        case pro::Error::Read:
            return ImportIssue::Unreadable;
        default:
            break;
        }
    }
    if (result.status != ToolStatus::Ok)
        return probeFailure(result.status);
    const auto obj = QJsonDocument::fromJson(result.output).object();
    source.dimensions = QSize(obj.value("width"_L1).toInt(), obj.value("height"_L1).toInt());
    source.storedDimensions = source.dimensions;
    const int bits = obj.value("bits"_L1).toInt();
    source.studioTiff = source.format == FileFormat::Tiff || source.format == FileFormat::BigTiff;
    source.hdrImage = bits == 32
                      && (source.studioTiff || source.format == FileFormat::Exr
                          || source.format == FileFormat::Hdr || source.format == FileFormat::Pfm);
    if (source.studioTiff)
        source.pages = obj.value("pages"_L1).toInt(1);
    if ((bits != 8 && bits != 16 && bits != 32) || !obj.value("alpha"_L1).isBool()
        || obj.value("format"_L1).toString() != formatName(source.format))
        return ImportIssue::ToolFailed;
    source.hasAlphaChannel = obj.value("alpha"_L1).toBool();
    source.dngExport = isRawInput(source.format) && obj.value("dngExport"_L1).toBool();
    return checkDimensions(source.dimensions);
}

ConversionError convertProImage(const FileSource &source, FileFormat target, const QString &stage,
                                const CancelCheck &canceled, const ConversionOptions &options)
{
    if ((isProInput(target) && !isStudioFormat(target)
         && (target != FileFormat::Dng || !allowsDng(source) || source.format == target))
        || (!isPrecisionTarget(target) && !isStudioFormat(target) && target != FileFormat::Tiff32
            && !isProInput(source.format) && !source.studioTiff))
        return ConversionError::UnsupportedTarget;
    if (source.hdrImage
        && (!std::isfinite(options.exposure) || std::abs(options.exposure) > 10
            || options.toneMap < 0 || options.toneMap > 3))
        return ConversionError::UnsupportedTarget;
    const auto result = runTool(
        Tool::ProImaging,
        { u"--convert"_s, source.path,
          isProInput(source.format) ? formatName(source.format) : outputSuffix(source.format),
          formatName(target), stage, QString::number(source.dimensions.width()),
          QString::number(source.dimensions.height()),
          QString::number(source.pages > 1 ? options.tiffPage : 1),
          options.profile.isEmpty() ? u"keep"_s : options.profile,
          QString::number(source.hdrImage ? options.exposure : 0.0, 'g', 16),
          QString::number(source.hdrImage ? options.toneMap : 0) },
        180000, canceled);
    if (result.status == ToolStatus::Failed) {
        switch (static_cast<pro::Error>(result.exitCode)) {
        case pro::Error::Read:
            return ConversionError::Unreadable;
        case pro::Error::Write:
            return ConversionError::Encode;
        case pro::Error::Verify:
            return ConversionError::Validation;
        case pro::Error::Invalid:
        case pro::Error::NoComposite:
        case pro::Error::TooLarge:
        case pro::Error::Unsupported:
            return ConversionError::Decode;
        default:
            break;
        }
    }
    if (result.status == ToolStatus::Ok && result.output.trimmed() != "verified")
        return ConversionError::Validation;
    return toolFailure(result.status);
}

} // namespace engineer
