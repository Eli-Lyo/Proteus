// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "StudioInternal.h"

#include <QImageReader>
#include <QScopeGuard>
#include <cmath>
#include <cstring>
#include <limits>

using namespace Qt::StringLiterals;

namespace pro {
namespace studio {

QImage converted(const QImage &pixels, const QColorSpace &space, bool floating)
{
    const bool alpha = pixels.hasAlphaChannel();
    const auto format = floating ? (alpha ? QImage::Format_RGBA32FPx4 : QImage::Format_RGBX32FPx4)
                                 : (alpha ? QImage::Format_RGBA64 : QImage::Format_RGBX64);
    auto result = pixels;
    if (!result.colorSpace().isValid())
        result.setColorSpace(QColorSpace::SRgb);
    if (result.colorSpace() == space)
        result.convertTo(format);
    else
        result.convertToColorSpace(space, format);
    if (result.format() != format || result.colorSpace() != space)
        return {};
    return result;
}

bool sameImage(const QImage &expected, const QImage &received)
{
    if (expected.isNull() || expected.size() != received.size()
        || expected.format() != received.format() || expected.colorSpace() != received.colorSpace())
        return false;
    const auto bytes = size_t(expected.width()) * size_t(expected.depth() / 8);
    for (int y = 0; y < expected.height(); ++y)
        if (std::memcmp(expected.constScanLine(y), received.constScanLine(y), bytes))
            return false;
    return true;
}

} // namespace studio

// Exposure is a power-of-two multiplier on linear RGB. Keep straight alpha
// unchanged. Mode 0 passes the extended range to the existing output encoder.
Error adjustHdr(QImage &pixels, double exposure, int toneMap)
{
    if (!std::isfinite(exposure) || exposure < -10 || exposure > 10 || toneMap < 0 || toneMap > 3)
        return Error::Invalid;
    if (!toneMap && !exposure)
        return Error::None;
    auto linear = studio::converted(pixels, QColorSpace::SRgbLinear, true);
    if (linear.isNull())
        return Error::Unsupported;
    pixels = std::move(linear);
    const double scale = std::exp2(exposure);
    for (int y = 0; y < pixels.height(); ++y) {
        auto *p = reinterpret_cast<float *>(pixels.scanLine(y));
        for (int x = 0; x < pixels.width(); ++x, p += 4) {
            double channels[3];
            for (int c = 0; c < 3; ++c) {
                const double v = p[c] * scale;
                if (!std::isfinite(v)
                    || (!toneMap && std::abs(v) > std::numeric_limits<float>::max()))
                    return Error::Unsupported;
                channels[c] = toneMap ? qMax(0., v) : v;
            }
            if (toneMap == 2) {
                // Reinhard maps luminance to Y/(1+Y) while preserving chromaticity.
                const double luma = .2126 * channels[0] + .7152 * channels[1] + .0722 * channels[2];
                for (auto &v : channels)
                    v /= 1. + luma;
            } else if (toneMap == 3) {
                // Per-channel ACES filmic approximation by Krzysztof Narkowicz.
                for (auto &v : channels)
                    v = (v * (2.51 * v + .03)) / (v * (2.43 * v + .59) + .14);
            }
            for (int c = 0; c < 3; ++c)
                p[c] = float(toneMap ? qBound(0., channels[c], 1.) : channels[c]);
        }
    }
    return Error::None;
}

Error convertProfile(QImage &pixels, const QString &profile)
{
    QColorSpace target;
    if (profile == u"srgb")
        target = QColorSpace::SRgb;
    else if (profile == u"linear")
        target = QColorSpace::SRgbLinear;
    else if (profile == u"p3")
        target = QColorSpace::DisplayP3;
    else if (profile == u"adobe-rgb")
        target = QColorSpace::AdobeRgb;
    else
        return Error::Unsupported;
    const bool floating = pixels.format() == QImage::Format_RGBA32FPx4
                          || pixels.format() == QImage::Format_RGBX32FPx4;
    auto image = studio::converted(pixels, target, floating);
    if (image.isNull())
        return Error::Invalid;
    pixels = std::move(image);
    return Error::None;
}

Error readStudio(const QString &path, const QString &suffix, bool decode, Image &out, int page,
                 int *pages)
{
    out = {};
    if (pages)
        *pages = 1;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Error::Read;
    if (file.size() <= 0)
        return Error::Invalid;
    if (file.size() > maxBytes)
        return Error::TooLarge;
    if (studio::tiff(suffix))
        return studio::readTiff(file, studio::big(suffix), decode, out, page, pages);
    if (page != 0)
        return Error::Invalid;
    if (suffix == u"hdr")
        return studio::readHdr(file, decode, out);
    if (suffix == u"exr")
        return studio::readExr(file, decode, out);
    if (suffix == u"pfm")
        return studio::readPfm(file, decode, out);
    if (suffix == u"jp2" || suffix == u"j2k")
        return studio::readJp2(file, suffix == u"j2k", decode, out);
    return Error::Unsupported;
}

Error writeStudio(const QString &path, const QString &suffix, const QImage &pixels)
{
    if (!studio::validSize(pixels.width(), pixels.height()))
        return Error::TooLarge;
    const bool jp2 = suffix == u"jp2" || suffix == u"j2k";
    const bool isTiff = studio::tiff(suffix);
    if (!jp2 && !isTiff && suffix != u"exr" && suffix != u"hdr" && suffix != u"pfm")
        return Error::Unsupported;
    auto profile = QColorSpace(jp2 ? QColorSpace::SRgb : QColorSpace::SRgbLinear);
    if (isTiff && pixels.colorSpace().colorModel() == QColorSpace::ColorModel::Rgb)
        profile = pixels.colorSpace();
    auto normalized = studio::converted(pixels, profile, !jp2);
    if (suffix == u"pfm" && normalized.hasAlphaChannel()) {
        // Drop alpha without compositing. Generic image conversions can
        // discard negative and over-white values hidden behind transparency.
        if (normalized.format() != QImage::Format_RGBA32FPx4
            || !normalized.reinterpretAsFormat(QImage::Format_RGBX32FPx4))
            return Error::Unsupported;
        for (int y = 0; y < normalized.height(); ++y) {
            auto *line = reinterpret_cast<float *>(normalized.scanLine(y));
            for (int x = 0; x < normalized.width(); ++x)
                line[4 * x + 3] = 1.f;
        }
    }
    if (normalized.isNull())
        return Error::Invalid;
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite | QIODevice::NewOnly))
        return Error::Write;
    auto cleanup = qScopeGuard([&] { file.remove(); });
    const auto saved = jp2      ? studio::saveJp2(file, suffix == u"j2k", normalized)
                       : isTiff ? studio::writeTiff(file, studio::big(suffix), normalized, {})
                       : suffix == u"exr" ? studio::saveExr(file, normalized)
                       : suffix == u"pfm" ? studio::savePfm(file, normalized)
                                          : studio::saveHdr(file, normalized);
    if (saved != Error::None)
        return saved;
    if (!file.flush() || file.error() != QFile::NoError || file.size() <= 0)
        return Error::Write;
    if (file.size() > maxBytes)
        return Error::TooLarge;
    file.close();
    Image verify;
    if (readStudio(path, suffix, true, verify) != Error::None || verify.size != pixels.size())
        return Error::Verify;
    // RGBE uses a shared exponent and drops alpha. Other codecs here are lossless.
    if (suffix != u"hdr" && !studio::sameImage(normalized, verify.pixels))
        return Error::Verify;
    cleanup.dismiss();
    return Error::None;
}

Error writeStudioPages(const QString &path, const QString &suffix, const QStringList &pngs)
{
    if (!studio::tiff(suffix) || pngs.isEmpty() || pngs.size() > 1024)
        return Error::Unsupported;
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite | QIODevice::NewOnly))
        return Error::Write;
    auto cleanup = qScopeGuard([&] { file.remove(); });
    const auto status = studio::writeTiff(file, studio::big(suffix), {}, pngs);
    if (status != Error::None)
        return status;
    if (!file.flush() || file.error() != QFile::NoError || file.size() <= 0)
        return Error::Write;
    if (file.size() > maxBytes)
        return Error::TooLarge;
    file.close();
    for (int i = 0; i < pngs.size(); ++i) {
        int count = 0;
        Image result;
        if (readStudio(path, suffix, true, result, i, i == 0 ? &count : nullptr) != Error::None
            || (!i && count != pngs.size()))
            return Error::Verify;
        const auto original = QImageReader(pngs[i], "png"_ba).read();
        auto space = original.colorSpace();
        if (space.colorModel() != QColorSpace::ColorModel::Rgb)
            space = QColorSpace::SRgb;
        if (!studio::sameImage(studio::converted(original, space, false), result.pixels))
            return Error::Verify;
    }
    cleanup.dismiss();
    return Error::None;
}

} // namespace pro
