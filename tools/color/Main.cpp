// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Lut.h"
#include "engines/image/ImageEncoder.h"

#include <QColorSpace>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <new>

using namespace Qt::StringLiterals;
namespace colorTool {
namespace {
using E = Error;
using F = engineer::FileFormat;
quint16 to16(float value)
{
    return quint16(qRound(std::clamp(value, 0.f, 1.f) * 65535.0f));
}

E save(const QString &path, QImage image, F target, bool precision)
{
    QFile file(path);
    if (!file.open(QFile::WriteOnly | QFile::NewOnly))
        return E::Write;
    auto discard = qScopeGuard([&] { file.remove(); });
    if (!precision) {
        image = image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_RGBA8888
                                                              : QImage::Format_RGBX8888);
        if (!engineer::encodeImage(file, image, target))
            return E::Write;
    } else {
        if (target != F::Png && target != F::Tiff)
            return E::Unsupported;
        QImageWriter writer(&file, target == F::Png ? "png" : "tiff");
        if (!writer.write(image))
            return E::Write;
    }
    if (!file.flush())
        return E::Write;
    file.close();
    if (!precision) {
        if (!engineer::validateImage(path, target, image.size()))
            return E::Verify;
    } else {
        const auto actual = QImageReader(path).read();
        if (actual.isNull() || actual.depth() != 64 || actual.size() != image.size()
            || actual.hasAlphaChannel() != image.hasAlphaChannel()
            || (image.colorSpace().isValid() && actual.colorSpace() != image.colorSpace())
            || actual.convertToFormat(image.format()) != image)
            return E::Verify;
    }
    discard.dismiss();
    return E::None;
}

E hald(const Lut &lut, const QString &path)
{
    if (lut.dimensions != 3 || !lut.unit() || !lut.normalized())
        return E::Unsupported;
    const int level = int(std::ceil(std::sqrt(lut.size)));
    const int n = level * level;
    const int side = level * n;
    QImage pixels(side, side, QImage::Format_RGBX64);
    if (pixels.isNull())
        return E::TooLarge;
    const float scale = 1.f / (n - 1);
    for (int y = 0; y < side; ++y) {
        auto *row = reinterpret_cast<QRgba64 *>(pixels.scanLine(y));
        for (int x = 0; x < side; ++x) {
            const int i = y * side + x;
            const auto rgb =
                n == lut.size
                    ? lut.samples[i]
                    : lut.sample({ (i % n) * scale, (i / n % n) * scale, (i / (n * n)) * scale });
            row[x] = QRgba64::fromRgba64(to16(rgb[0]), to16(rgb[1]), to16(rgb[2]), 65535);
        }
    }
    return save(path, std::move(pixels), F::Png, true);
}

E apply(const Lut &lut, const QStringList &args)
{
    const auto codec = engineer::formatForPath(args[4]);
    if (!engineer::imageTargets().contains(codec) || (args[5] != u"8" && args[5] != u"16"))
        return E::Unsupported;
    const int width = args[6].toInt(), height = args[7].toInt();
    if (width <= 0 || height <= 0 || qint64(width) * height > 64LL * 1024 * 1024)
        return E::TooLarge;
    QImageReader reader(args[3], "png");
    if (reader.size() != QSize(width, height))
        return E::Invalid;
    auto image = reader.read();
    if (image.isNull() || image.size() != QSize(width, height))
        return E::Invalid;
    // Working values are already expressed in the profile chosen in Studio.
    // A gray source gains chroma through an RGB table, so expand it to sRGB.
    if (image.colorSpace().isValid()
        && image.colorSpace().colorModel() == QColorSpace::ColorModel::Gray)
        image.convertToColorSpace(QColorSpace::SRgb);
    image = std::move(image).convertToFormat(image.hasAlphaChannel() ? QImage::Format_RGBA64
                                                                     : QImage::Format_RGBX64);
    if (image.isNull())
        return E::TooLarge;
    for (int y = 0; y < height; ++y) {
        auto *row = reinterpret_cast<QRgba64 *>(image.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const auto px = row[x];
            const auto p =
                lut.sample({ px.red() / 65535.0f, px.green() / 65535.0f, px.blue() / 65535.0f });
            row[x] = QRgba64::fromRgba64(to16(p[0]), to16(p[1]), to16(p[2]), px.alpha());
        }
    }
    return save(args[4], std::move(image), codec, args[5] == u"16");
}

E run(const QStringList &args)
{
    const bool probe = args.size() == 3 && args[1] == u"--probe";
    const bool convert = args.size() == 4 && args[1] == u"--convert";
    const bool process = args.size() == 8 && args[1] == u"--apply";
    if (!probe && !convert && !process)
        return E::Invalid;
    Lut lut;
    const auto err = readLut(args[2], lut);
    if (err != E::None)
        return err;
    if (probe) {
        const auto bytes = QJsonDocument(QJsonObject{ { u"dimensions"_s, lut.dimensions },
                                                      { u"size"_s, lut.size },
                                                      { u"unit"_s, lut.unit() },
                                                      { u"normalized"_s, lut.normalized() } })
                               .toJson(QJsonDocument::Compact);
        std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
        return E::None;
    }
    const QFileInfo dest(args[convert ? 3 : 4]);
    if (!dest.isAbsolute() || dest.exists() || dest.isSymLink())
        return E::Write;
    const auto result = process                             ? apply(lut, args)
                        : dest.suffix().toLower() == u"png" ? hald(lut, args[3])
                                                            : writeLut(args[3], lut);
    if (result == E::None)
        std::puts("verified");
    return result;
}
} // namespace
} // namespace colorTool

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QImageReader::setAllocationLimit(512);
    try {
        return int(colorTool::run(app.arguments()));
    } catch (const std::bad_alloc &) {
        return int(colorTool::Error::TooLarge);
    } catch (...) {
        return int(colorTool::Error::Invalid);
    }
}
