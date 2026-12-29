// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ProImage.h"

#include "engines/image/ImageReader.h"
#include "platform/FileIdentity.h"

#include <QColorSpace>
#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QScopeGuard>

#include <cstring>
#include <utility>

using namespace Qt::StringLiterals;

namespace pro {
namespace {

bool highDepth(QImage::Format format)
{
    return format == QImage::Format_Grayscale16 || format == QImage::Format_RGBX64
           || format == QImage::Format_RGBA64 || format == QImage::Format_RGBA64_Premultiplied;
}

bool gray(QImage::Format format)
{
    return format == QImage::Format_Grayscale16 || format == QImage::Format_Grayscale8;
}

// Qt can fall back to an 8-bit display conversion for unsupported TIFF layouts.
// Compare against the original samples, even if the decoded image looks valid.
Error tiffSamples(QFile &file, Image &out)
{
    const auto header = file.read(4);
    QDataStream stream(&file);
    stream.setByteOrder(header.startsWith('I') ? QDataStream::LittleEndian
                                               : QDataStream::BigEndian);
    quint32 offset;
    quint16 entries;
    stream >> offset;
    if (offset < 8 || !file.seek(offset))
        return Error::Invalid;
    stream >> entries;
    if (!entries || qint64(offset) + 6 + 12LL * entries > file.size())
        return Error::Invalid;

    int samples = 1, photometric = -1, bits = 1;
    for (int i = 0; i < entries; ++i) {
        if (!file.seek(qint64(offset) + 2 + 12LL * i))
            return Error::Invalid;
        quint16 tag, type;
        quint32 count;
        stream >> tag >> type >> count;
        if (tag != 258 && tag != 262 && tag != 277 && tag != 284 && tag != 338 && tag != 339)
            continue;
        if (type != 3 || !count || count > 4) // TIFF SHORT, at most RGBA.
            return Error::Unsupported;
        if (count > 2) {
            quint32 values;
            stream >> values;
            if (qint64(values) + 2 * count > file.size() || !file.seek(values))
                return Error::Invalid;
        }
        quint16 value;
        stream >> value;
        for (quint32 k = 1; k < count; ++k) {
            quint16 other;
            stream >> other;
            if (other != value)
                return Error::Unsupported;
        }
        if (stream.status() != QDataStream::Ok)
            return Error::Invalid;
        switch (tag) {
        case 258:
            bits = value;
            break;
        case 262:
            photometric = value;
            break;
        case 277:
            samples = value;
            break;
        case 284: // PlanarConfiguration
        case 339: // SampleFormat
            if (value != 1)
                return Error::Unsupported;
            break;
        case 338:
            if (count != 1 || (value != 1 && value != 2))
                return Error::Unsupported;
            out.alpha = true;
            break;
        }
    }
    const bool rgb = photometric == 2 && samples == (out.alpha ? 4 : 3);
    // For white-is-zero and palette TIFF, Qt converts to RGB32. The loss
    // of precision is detectable at probe time without allocating pixels.
    const bool mono =
        samples == 1 && !out.alpha
        && (photometric == 1 || (bits < 16 && (photometric == 0 || photometric == 3)));
    if ((!rgb && !mono) || (bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 16))
        return Error::Unsupported;
    out.bits = bits;
    return Error::None;
}

// A PNG grayscale image needs a grayscale ICC profile. Use the same white
// point and transfer curve as sRGB for untagged input, without changing samples.
bool tagImage(QImage &pixels)
{
    auto space = pixels.colorSpace();
    if (!space.isValid()) {
        if (!space.iccProfile().isEmpty())
            return false;
        space = QColorSpace(QColorSpace::SRgb);
        if (gray(pixels.format()))
            space = QColorSpace(space.whitePoint(), space.transferFunction());
        pixels.setColorSpace(space);
    }
    return space.colorModel() == QColorSpace::ColorModel::Rgb
           || (gray(pixels.format()) && space.colorModel() == QColorSpace::ColorModel::Gray);
}

bool verify(QFile &file, const QByteArray &codec, const QImage &expected)
{
    if (!file.seek(0))
        return false;
    QImageReader reader(&file, codec);
    if (!reader.canRead() || reader.imageCount() != 1 || reader.size() != expected.size()
        || reader.transformation() != QImageIOHandler::TransformationNone)
        return false;
    const auto check = reader.read();
    if (check.size() != expected.size() || check.format() != expected.format()
        || !check.colorSpace().isValid()
        || check.colorSpace().iccProfile() != expected.colorSpace().iccProfile())
        return false;
    const size_t rowBytes = size_t(expected.width()) * size_t(expected.depth() / 8);
    for (int y = 0; y < check.height(); ++y) {
        if (std::memcmp(check.constScanLine(y), expected.constScanLine(y), rowBytes) != 0)
            return false;
    }
    return true;
}

} // namespace

Error readPrecision(const QString &path, const QString &suffix, bool decode, Image &out)
{
    out = {};
    const bool png = suffix == u"png";
    if (!png && suffix != u"tif" && suffix != u"tiff")
        return Error::Unsupported;

    Image image;
    const auto inspection = engineer::inspectImage(path, decode ? &image.pixels : nullptr);
    using engineer::ImportIssue;
    switch (inspection.issue) {
    case ImportIssue::None:
        break;
    case ImportIssue::TooLarge:
        return Error::TooLarge;
    case ImportIssue::Unsupported:
    case ImportIssue::MultipleImages:
    case ImportIssue::MissingDecoder:
        return Error::Unsupported;
    case ImportIssue::Unreadable:
        return Error::Read;
    default:
        return Error::Invalid;
    }
    const auto &source = inspection.source;
    if (source.format != (png ? engineer::FileFormat::Png : engineer::FileFormat::Tiff))
        return Error::Invalid;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)
        || source.identity != engineer::fileIdentity(file, QFileInfo(file))
        || source.bytes != file.size() || source.modified != QFileInfo(file).lastModified().toUTC())
        return Error::Read;
    image.size = source.dimensions;
    if (png) {
        const auto header = file.read(26);
        if (header.size() != 26)
            return Error::Invalid;
        image.bits = quint8(header.at(24));
        image.alpha = source.hasAlphaChannel.value_or(false);
    } else {
        const auto error = tiffSamples(file, image);
        if (error != Error::None)
            return error;
    }
    if (decode) {
        if (highDepth(image.pixels.format()) != (image.bits == 16)
            || (image.alpha && !image.pixels.hasAlphaChannel()) || !tagImage(image.pixels))
            return Error::Unsupported;
        image.alpha = image.pixels.hasAlphaChannel();
    }
    out = std::move(image);
    return Error::None;
}

Error writePrecision(const QString &path, const QString &suffix, const QImage &pixels)
{
    const bool png = suffix == u"png";
    if (!png && suffix != u"tif" && suffix != u"tiff")
        return Error::Unsupported;
    if (pixels.isNull())
        return Error::Invalid;
    if (qint64(pixels.width()) * pixels.height() > maxPixels)
        return Error::TooLarge;
    const bool monochrome =
        gray(pixels.format()) && pixels.colorSpace().colorModel() != QColorSpace::ColorModel::Rgb;
    const auto format = monochrome                 ? QImage::Format_Grayscale16
                        : pixels.hasAlphaChannel() ? QImage::Format_RGBA64
                                                   : QImage::Format_RGBX64;
    auto image = pixels.convertToFormat(format);
    if (image.isNull())
        return Error::TooLarge;
    if (!tagImage(image))
        return Error::Unsupported;

    QFile file(path);
    if (!file.open(QIODevice::ReadWrite | QIODevice::NewOnly))
        return Error::Write;
    auto discard = qScopeGuard([&] { file.remove(); });
    const QByteArray codec = png ? "png"_ba : "tiff"_ba;
    if (!QImageWriter(&file, codec).write(image) || !file.flush() || file.error() != QFile::NoError)
        return Error::Write;
    if (file.size() > maxBytes)
        return Error::TooLarge;
    if (!verify(file, codec, image))
        return Error::Verify;
    discard.dismiss();
    return Error::None;
}

} // namespace pro
