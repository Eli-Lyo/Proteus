// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "IconFormats.h"
#include "ProImage.h"
#include "Studio.h"
#include <QDir>
#include <QJsonArray>

#include "core/FileSource.h"
#include "engines/image/ImageEncoder.h"
#include "engines/image/ImageReader.h"

#include <QColorSpace>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>
#include <new>

using namespace Qt::StringLiterals;
using namespace engineer;

namespace pro {
namespace {
using F = FileFormat;
Error readInput(const QString &path, FileFormat input, bool decode, Image &out, int page,
                int *pages)
{
    QFileInfo info(path);
    if (!info.isAbsolute() || !info.isFile() || info.size() <= 0)
        return Error::Read;
    if (info.size() > maxBytes)
        return Error::TooLarge;
    const auto suffix = info.suffix().toLower();
    if (input == F::Icns || input == F::Tga)
        return readIconFormat(path, suffix, decode, out);
    if (isStudioFormat(input) || input == F::Tiff) {
        const auto status = readStudio(path, outputSuffix(input), decode, out, page, pages);
        if (status != Error::Unsupported || input != F::Tiff || page != 0 || *pages > 1)
            return status;
        // Retain the original reader for classic single-page TIFF compression
        // variants outside the studio codec's scope.
        *pages = 1;
        return readPrecision(path, outputSuffix(input), decode, out);
    }
    if (isRawInput(input))
        return readRaw(path, suffix, decode, out);
    if (isLayeredInput(input))
        return readLayers(path, suffix, decode, out);
    if (!decode)
        return Error::Unsupported;

    // Name mismatches use the codec previously detected by the application.
    // Both readers repeat the structural and animation checks on the open input.
    if (input == FileFormat::Png)
        return readPrecision(path, outputSuffix(input), true, out);
    const auto result = inspectImage(path, &out.pixels);
    if (result.issue != ImportIssue::None || result.source.format != input)
        return Error::Invalid;
    out.size = out.pixels.size();
    out.alpha = out.pixels.hasAlphaChannel();
    out.bits = out.pixels.depth() > 32 ? 16 : 8;
    return Error::None;
}

Error savePrecision(const QString &path, const QString &suffix, Image &image,
                    const QString &profile)
{
    const bool automatic = profile.isEmpty() || profile == u"keep";
    if (!automatic || image.bits == 32) {
        const auto converted = convertProfile(image.pixels, automatic ? u"srgb"_s : profile);
        if (converted != Error::None)
            return converted;
    }
    return writePrecision(path, suffix, image.pixels);
}

int pageJob(const QString &manifest)
{
    QFile file(manifest);
    if (!QFileInfo(manifest).isAbsolute() || !file.open(QIODevice::ReadOnly)
        || file.size() > 8 * 1024 * 1024)
        return 1;
    const auto spec = QJsonDocument::fromJson(file.readAll()).object();
    const auto action = spec.value(u"action"_s).toString();
    const auto destination = spec.value(u"output"_s).toString();
    const QFileInfo output(destination);
    if (!output.isAbsolute() || output.isSymLink() || output.isJunction())
        return 1;
    QStringList paths;
    const bool join = action == u"join-tiff";
    for (const auto &item : spec.value(u"inputs"_s).toArray()) {
        const auto path = item.toString();
        const auto type = formatForPath(path);
        if (!QFileInfo(path).isAbsolute() || !QFileInfo(path).isFile()
            || (join ? type != F::Png : (type != F::Tiff && type != F::BigTiff)))
            return 1;
        paths.append(path);
    }
    if (paths.isEmpty() || paths.size() > 1024)
        return 6;
    if (join) {
        if (output.exists() || output.suffix() != u"tif")
            return 1;
        const auto error = writeStudioPages(destination, u"tif"_s, paths);
        if (error != Error::None)
            return error == Error::TooLarge ? 6 : 5;
        std::printf("%d", int(paths.size()));
        return 0;
    }
    QDir dir(destination);
    if (action != u"split-tiff" || paths.size() != 1 || !dir.exists()
        || !dir.isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
        return 1;
    int count = 1;
    qint64 total = 0;
    for (int i = 0; i < count; ++i) {
        Image image;
        const auto error = readStudio(paths.first(), outputSuffix(formatForPath(paths.first())),
                                      true, image, i, i ? nullptr : &count);
        if (error != Error::None || count < 1 || count > 1024)
            return error == Error::TooLarge ? 6 : 1;
        total += qint64(image.size.width()) * image.size.height();
        if (total > 268435456LL)
            return 6;
        if (savePrecision(dir.filePath(u"page-%1.png"_s.arg(i + 1, 4, 10, u'0')), u"png"_s, image,
                          {})
            != Error::None)
            return 5;
    }
    std::printf("%d", count);
    return 0;
}

Error run(const QStringList &args)
{
    const bool probe = args.size() == 3 && args.at(1) == "--probe"_L1;
    if (!probe
        && !((args.size() == 8 || args.size() == 10 || args.size() == 12)
             && args.at(1) == "--convert"_L1))
        return Error::Invalid;
    const auto &path = args.at(2);
    auto input = formatForPath(path);
    if (categoryOf(input) != Category::Image || (probe && !isProInput(input) && input != F::Tiff))
        return Error::Unsupported;
    FileFormat target = FileFormat::Unknown;
    if (!probe) {
        if (!isProInput(input)) {
            // Resolve the wire name through the same closed image registry as the picker.
            input = formatForSuffix(args.at(3));
            if (categoryOf(input) != Category::Image || isProInput(input))
                return Error::Unsupported;
        }
        if (args.at(3) != (isProInput(input) ? formatName(input) : outputSuffix(input)))
            return Error::Invalid;
        auto formats = imageTargets();
        formats << F::Png16 << F::Tiff16 << F::Tiff32 << F::BigTiff << F::Jp2 << F::J2k << F::Exr
                << F::Hdr << F::Pfm << F::Tga << F::Icns;
        if (isRawInput(input) && input != FileFormat::Dng)
            formats.append(FileFormat::Dng);
        for (const auto candidate : formats)
            if (args.at(4) == formatName(candidate))
                target = candidate;
        if (target == FileFormat::Unknown
            || (!isProInput(input) && input != F::Tiff && !isPrecisionTarget(target)
                && !isStudioFormat(target) && target != F::Tiff32))
            return Error::Unsupported;
        const QFileInfo dest(args.at(5));
        if (!dest.isAbsolute() || dest.exists() || dest.isSymLink()
            || dest.suffix() != outputSuffix(target))
            return Error::Write;
    }

    Image image;
    if (target == FileFormat::Dng) {
        const QFileInfo src(path);
        if (!src.isAbsolute() || !src.isFile())
            return Error::Invalid;
        const auto written = readRaw(path, src.suffix().toLower(), true, image, args.at(5),
                                     QSize(args.at(6).toInt(), args.at(7).toInt()));
        if (written == Error::None)
            std::puts("verified");
        return written;
    }
    int pages = 1;
    int page = args.size() >= 10 ? args.at(8).toInt() : 1;
    if (page < 1 || page > 1024 || (page != 1 && input != F::Tiff && input != F::BigTiff))
        return Error::Invalid;
    const auto error = readInput(path, input, !probe, image, page - 1, &pages);
    if (error != Error::None)
        return error;
    if (image.size.isEmpty() || qint64(image.size.width()) * image.size.height() > maxPixels)
        return Error::TooLarge;
    if (probe) {
        const QJsonObject obj{ { u"width"_s, image.size.width() },
                               { u"height"_s, image.size.height() },
                               { u"alpha"_s, image.alpha },
                               { u"bits"_s, image.bits },
                               { u"pages"_s, pages },
                               { u"dngExport"_s, image.dngExport },
                               { u"format"_s, formatName(input) } };
        const auto data = QJsonDocument(obj).toJson(QJsonDocument::Compact);
        std::fwrite(data.constData(), 1, size_t(data.size()), stdout);
        return Error::None;
    }
    auto &pixels = image.pixels;
    if (pixels.isNull() || pixels.size() != image.size
        || (page == 1 && image.size != QSize(args.at(6).toInt(), args.at(7).toInt())))
        return Error::Invalid;
    const auto &output = args.at(5);
    if (args.size() == 12 && image.bits == 32) {
        bool evOk = false, toneOk = false;
        const double exposure = args.at(10).toDouble(&evOk);
        const int tone = args.at(11).toInt(&toneOk);
        if (!evOk || !toneOk || tone < 0 || tone > 3)
            return Error::Invalid;
        const bool floating = target == F::Exr || target == F::Hdr || target == F::Pfm
                              || target == F::BigTiff || target == F::Tiff32;
        const auto status = adjustHdr(pixels, exposure, floating ? 0 : tone);
        if (status != Error::None)
            return status;
    }
    if (isStudioFormat(target) || target == F::Tiff32) {
        const auto saved = (target == F::Tga || target == F::Icns)
                               ? writeIconFormat(output, outputSuffix(target), pixels)
                               : writeStudio(output, outputSuffix(target), pixels);
        if (saved != Error::None)
            return saved;
    } else if (isPrecisionTarget(target)
               || (image.bits > 8 && (target == FileFormat::Tiff || target == FileFormat::Png))) {
        const auto saved = savePrecision(output, outputSuffix(target), image, args.value(9));
        if (saved != Error::None)
            return saved;
    } else {
        // Deliver ordinary screen images in sRGB. Flatten alpha only in the
        // common encoder so JPEG/BMP use the app's standard white background.
        const auto srgb = QColorSpace(QColorSpace::SRgb);
        if (pixels.colorSpace().isValid()) {
            pixels.convertToColorSpace(srgb, pixels.hasAlphaChannel() ? QImage::Format_RGBA8888
                                                                      : QImage::Format_RGB32);
        } else {
            pixels.setColorSpace(srgb);
        }
        QFile file(output);
        if (pixels.isNull() || !file.open(QIODevice::NewOnly | QIODevice::WriteOnly)
            || !encodeImage(file, pixels, target) || !file.flush())
            return Error::Write;
        file.close();
        pixels = {};
        if (!validateImage(output, target, image.size))
            return Error::Verify;
    }
    std::puts("verified");
    return Error::None;
}

} // namespace
} // namespace pro

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QImageReader::setAllocationLimit(512);
    try {
        if (app.arguments().size() == 3 && app.arguments().at(1) == u"--job")
            return pro::pageJob(app.arguments().at(2));
        return int(pro::run(app.arguments()));
    } catch (const std::bad_alloc &) {
        return int(pro::Error::TooLarge);
    } catch (...) {
        return int(pro::Error::Invalid);
    }
}
