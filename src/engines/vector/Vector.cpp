// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Vector.h"
#include "engines/FileEngine.h"
#include "engines/image/ImageEncoder.h"
#include "vector/Protocol.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::StringLiterals;
namespace engineer {
namespace {
using F = FileFormat;
using vectorTool::Error;
bool vectorFormat(F input)
{
    return input == F::Svg || input == F::Eps || input == F::Emf || input == F::Wmf;
}
} // namespace

ImportIssue inspectVector(FileSource &source, const CancelCheck &canceled)
{
    if (!vectorFormat(source.format) || source.format != formatForPath(source.path))
        return ImportIssue::ContentMismatch;
    if (!toolAvailable(Tool::Vector))
        return ImportIssue::MissingStudio;
    if (source.bytes > vectorTool::MaxBytes)
        return ImportIssue::TooLarge;
    const auto result = runTool(Tool::Vector, { u"--probe"_s, source.path }, 30000, canceled);
    if (result.status == ToolStatus::Failed) {
        switch (static_cast<Error>(result.exitCode)) {
        case Error::Read:
            return ImportIssue::Unreadable;
        case Error::TooLarge:
            return ImportIssue::TooLarge;
        case Error::Unsupported:
            return ImportIssue::UnsupportedVector;
        case Error::Invalid:
            return ImportIssue::Corrupt;
        default:
            return ImportIssue::ToolFailed;
        }
    }
    if (result.status != ToolStatus::Ok)
        return probeFailure(result.status);
    const auto obj = QJsonDocument::fromJson(result.output).object();
    const auto size = QSize(obj.value("width"_L1).toInt(), obj.value("height"_L1).toInt());
    if (size.isEmpty() || qint64(size.width()) * size.height() > vectorTool::MaxPixels
        || obj.value("suffix"_L1).toString() != outputSuffix(source.format))
        return ImportIssue::ToolFailed;
    source.dimensions = size;
    source.storedDimensions = size;
    source.hasAlphaChannel = true;
    return ImportIssue::None;
}

QList<F> vectorTargets(F input)
{
    if (!vectorFormat(input) || !toolAvailable(Tool::Vector))
        return {};
    auto choices = imageTargets();
    if (const auto png = choices.indexOf(F::Png); png > 0)
        choices.move(png, 0);
    if (toolAvailable(Tool::Pdf))
        choices << F::Pdf;
    choices << F::Svg;
    if (input != F::Svg)
        choices << input;
    return choices;
}

ConversionError convertVector(const FileSource &source, F target, const QString &stage,
                              const CancelCheck &canceled, const ConversionOptions &options)
{
    if (source.format != formatForPath(source.path) || !vectorFormat(source.format))
        return ConversionError::UnsupportedSource;
    if (target == source.format || !vectorTargets(source.format).contains(target))
        return ConversionError::UnsupportedTarget;
    const int dpi = target == F::Svg || target == F::Pdf ? 96 : options.dpi;
    const auto result = runTool(Tool::Vector,
                                { u"--convert"_s, source.path, outputSuffix(target), stage,
                                  QString::number(dpi), QString::number(source.dimensions.width()),
                                  QString::number(source.dimensions.height()) },
                                120000, canceled);
    if (result.status == ToolStatus::Failed) {
        switch (static_cast<Error>(result.exitCode)) {
        case Error::Read:
            return ConversionError::Unreadable;
        case Error::Write:
            return ConversionError::Write;
        case Error::Verify:
            return ConversionError::Validation;
        case Error::Invalid:
        case Error::Unsupported:
            return ConversionError::Decode;
        case Error::TooLarge:
            return ConversionError::LimitExceeded;
        default:
            return ConversionError::ToolFailed;
        }
    }
    if (result.status != ToolStatus::Ok)
        return toolFailure(result.status);
    if (result.output.trimmed() != "verified")
        return ConversionError::Validation;
    if (target == F::Pdf) {
        const auto pdf = inspectSource(stage, Category::Document, canceled);
        if (pdf.issue != ImportIssue::None || pdf.source.pages != 1)
            return ConversionError::Validation;
    }
    return ConversionError::None;
}
} // namespace engineer
