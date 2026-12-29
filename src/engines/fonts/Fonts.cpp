// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Fonts.h"
#include "fonts/Protocol.h"
#include <QJsonDocument>
#include <QJsonObject>
using namespace Qt::StringLiterals;

namespace engineer {
using F = FileFormat;
using fontTool::Error;

QList<F> fontTargetsForOutline(const FileSource &source)
{
    const F input = source.format;
    if (categoryOf(input) != Category::Font)
        return {};
    QList<F> targets;
    if (input == F::Ttf || input == F::Otf)
        targets << F::Woff2 << F::Woff << input;
    else {
        const F outline = source.fontOutline;
        if (outline == F::Unknown || outline == F::Ttf)
            targets << F::Ttf;
        if (outline == F::Unknown || outline == F::Otf)
            targets << F::Otf;
        targets << F::Woff2 << F::Woff;
    }
    return targets;
}

QList<F> fontTargets(F input, F outline)
{
    FileSource source;
    source.format = input;
    source.fontOutline = outline;
    return fontTargets(source);
}

QList<F> fontTargets(const FileSource &source)
{
    return toolAvailable(Tool::Fonts) ? fontTargetsForOutline(source) : QList<F>{};
}

ImportIssue inspectFont(FileSource &source, const CancelCheck &canceled)
{
    using I = ImportIssue;
    if (categoryOf(source.format) != Category::Font || source.format != formatForPath(source.path))
        return I::ContentMismatch;
    if (!toolAvailable(Tool::Fonts))
        return I::MissingStudio;
    if (source.bytes > fontTool::MaxBytes)
        return I::TooLarge;
    const auto result = runTool(Tool::Fonts, { u"--probe"_s, source.path }, 60000, canceled);
    if (result.status == ToolStatus::Failed) {
        switch (Error(result.exitCode)) {
        case Error::Read:
            return I::Unreadable;
        case Error::Unsupported:
            return I::UnsupportedFont;
        case Error::Mismatch:
            return I::ContentMismatch;
        case Error::TooLarge:
            return I::TooLarge;
        case Error::Invalid:
            return I::Corrupt;
        default:
            return I::ToolFailed;
        }
    }
    if (result.status != ToolStatus::Ok)
        return probeFailure(result.status);
    const auto obj = QJsonDocument::fromJson(result.output).object();
    const auto outline = formatForSuffix(obj.value("outline"_L1).toString());
    if ((outline != F::Ttf && outline != F::Otf)
        || obj.value("suffix"_L1).toString() != outputSuffix(source.format))
        return I::ToolFailed;
    source.fontOutline = outline;
    source.fontFamily = obj.value("family"_L1).toString();
    return I::None;
}

ConversionError convertFont(const FileSource &source, F target, const QString &stage,
                            const CancelCheck &canceled)
{
    using E = ConversionError;
    if (source.format != formatForPath(source.path) || categoryOf(source.format) != Category::Font
        || (source.fontOutline != F::Ttf && source.fontOutline != F::Otf))
        return E::UnsupportedSource;
    if (!toolAvailable(Tool::Fonts))
        return E::MissingTool;
    if (target == source.format || !fontTargets(source).contains(target))
        return E::UnsupportedTarget;
    const auto result = runTool(
        Tool::Fonts, { u"--convert"_s, source.path, stage, outputSuffix(source.fontOutline) },
        180000, canceled);
    if (result.status == ToolStatus::Failed) {
        switch (Error(result.exitCode)) {
        case Error::Read:
            return E::Unreadable;
        case Error::Write:
            return E::Write;
        case Error::Verify:
            return E::Validation;
        case Error::Unsupported:
            return E::UnsupportedSource;
        case Error::Invalid:
        case Error::Mismatch:
            return E::Decode;
        case Error::TooLarge:
            return E::LimitExceeded;
        default:
            return E::ToolFailed;
        }
    }
    if (result.status != ToolStatus::Ok)
        return toolFailure(result.status);
    return result.output.trimmed() == "verified" ? E::None : E::Validation;
}
} // namespace engineer
