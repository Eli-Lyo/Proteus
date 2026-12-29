// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "StudioInternal.h"

#include <QImageReader>
#include <QTransform>
#include <cmath>
#include <cstring>
#include <memory>
#include <tiffio.h>

using namespace Qt::StringLiterals;

namespace pro::studio {
namespace {

using Tiff = std::unique_ptr<TIFF, decltype(&TIFFClose)>;

// Let Qt own the file. This also keeps Windows Unicode paths and NewOnly semantics.
Tiff open(QFile &file, const char *mode)
{
    auto read = [](thandle_t f, void *p, tmsize_t n) -> tmsize_t {
        return static_cast<QFile *>(f)->read(static_cast<char *>(p), n);
    };
    auto write = [](thandle_t f, void *p, tmsize_t n) -> tmsize_t {
        auto &io = *static_cast<QFile *>(f);
        return n >= 0 && n <= maxBytes - io.pos() ? io.write(static_cast<char *>(p), n) : -1;
    };
    auto seek = [](thandle_t f, toff_t offset, int origin) -> toff_t {
        auto &io = *static_cast<QFile *>(f);
        if (origin == SEEK_CUR)
            offset += toff_t(io.pos());
        else if (origin == SEEK_END)
            offset += toff_t(io.size());
        return offset <= maxBytes && io.seek(qint64(offset)) ? offset : toff_t(-1);
    };
    auto size = [](thandle_t f) -> toff_t { return toff_t(static_cast<QFile *>(f)->size()); };
    auto options = std::unique_ptr<TIFFOpenOptions, decltype(&TIFFOpenOptionsFree)>(
        TIFFOpenOptionsAlloc(), TIFFOpenOptionsFree);
    if (!options)
        return { nullptr, TIFFClose };
    TIFFOpenOptionsSetMaxSingleMemAlloc(options.get(), maxBytes);
    TIFFOpenOptionsSetMaxCumulatedMemAlloc(options.get(), maxBytes);
    return { TIFFClientOpenExt(
                 "image", mode, &file, read, write, seek, [](thandle_t) { return 0; }, size,
                 nullptr, nullptr, options.get()),
             TIFFClose };
}

Error writePage(TIFF *t, const QImage &image, bool fp, int page, int total)
{
    const bool alpha = image.hasAlphaChannel();
    const int channels = alpha ? 4 : 3;
    const int bytes = fp ? 4 : 2;
    const int rowSize = channels * bytes * image.width();
    quint16 extra = EXTRASAMPLE_UNASSALPHA;
    const auto profile = image.colorSpace().iccProfile();
    if (!TIFFSetField(t, TIFFTAG_IMAGEWIDTH, image.width())
        || !TIFFSetField(t, TIFFTAG_IMAGELENGTH, image.height())
        || !TIFFSetField(t, TIFFTAG_BITSPERSAMPLE, bytes * 8)
        || !TIFFSetField(t, TIFFTAG_SAMPLESPERPIXEL, channels)
        || !TIFFSetField(t, TIFFTAG_SAMPLEFORMAT, fp ? SAMPLEFORMAT_IEEEFP : SAMPLEFORMAT_UINT)
        || !TIFFSetField(t, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_RGB)
        || !TIFFSetField(t, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG)
        || !TIFFSetField(t, TIFFTAG_COMPRESSION, COMPRESSION_ADOBE_DEFLATE)
        || !TIFFSetField(t, TIFFTAG_ROWSPERSTRIP, qMax(1, 65536 / rowSize))
        || (alpha && !TIFFSetField(t, TIFFTAG_EXTRASAMPLES, 1, &extra))
        || (total > 1 && !TIFFSetField(t, TIFFTAG_PAGENUMBER, page, total)) || profile.isEmpty()
        || !TIFFSetField(t, TIFFTAG_ICCPROFILE, quint32(profile.size()), profile.constData()))
        return Error::Write;
    QByteArray row(rowSize, Qt::Uninitialized);
    for (int y = 0; y < image.height(); ++y) {
        const auto *src = image.constScanLine(y);
        if (alpha)
            std::memcpy(row.data(), src, size_t(rowSize));
        else
            for (int x = 0; x < image.width(); ++x)
                std::memcpy(row.data() + x * 3 * bytes, src + x * 4 * bytes, size_t(3 * bytes));
        if (TIFFWriteScanline(t, row.data(), quint32(y)) != 1)
            return Error::Write;
    }
    return TIFFWriteDirectory(t) ? Error::None : Error::Write;
}

} // namespace

Error writeTiff(QFile &file, bool large, const QImage &pixels, const QStringList &pngs)
{
    auto handle = open(file, large ? "w8" : "w");
    if (!handle)
        return Error::Write;
    if (pngs.isEmpty())
        return writePage(handle.get(), pixels, true, 0, 1);
    qint64 budget = maxPixels;
    for (int i = 0; i < pngs.size(); ++i) {
        QImageReader reader(pngs[i], "png"_ba);
        const auto size = reader.size();
        if (!validSize(size.width(), size.height())
            || (budget -= qint64(size.width()) * size.height()) < 0)
            return Error::TooLarge;
        const auto input = reader.read();
        if (input.isNull() || input.size() != size)
            return Error::Read;
        auto space = input.colorSpace();
        if (space.colorModel() != QColorSpace::ColorModel::Rgb)
            space = QColorSpace::SRgb;
        const auto image = converted(input, space, false);
        if (image.isNull())
            return Error::Invalid;
        const auto result = writePage(handle.get(), image, false, i, int(pngs.size()));
        if (result != Error::None)
            return result;
    }
    return Error::None;
}

Error readTiff(QFile &file, bool requireBig, bool decode, Image &image, int page, int *pages)
{
    // Camera containers can expose a perfectly valid RGB preview as their
    // first directory. Never accept that preview as the requested TIFF image.
    if (file.peek(12).mid(8, 4) == QByteArrayView("CR\2\0", 4))
        return Error::Invalid;
    auto handle = open(file, "rm");
    TIFF *t = handle.get();
    if (!t || (requireBig && !TIFFIsBigTIFF(t)) || page < 0 || page >= 1024)
        return Error::Invalid;
    const auto isCameraOrPyramid = [t] {
        const quint8 *version = nullptr;
        quint16 count = 0;
        quint64 *children = nullptr;
        return TIFFGetField(t, TIFFTAG_DNGVERSION, &version)
               || TIFFGetField(t, TIFFTAG_SUBIFD, &count, &children);
    };
    if (isCameraOrPyramid())
        return Error::Invalid;
    if (pages) {
        int count = 1;
        while (!TIFFLastDirectory(t)) {
            if (++count > 1024)
                return Error::TooLarge;
            if (!TIFFReadDirectory(t) || isCameraOrPyramid())
                return Error::Invalid;
        }
        *pages = count;
    }
    if ((page || pages) && (!TIFFSetDirectory(t, quint32(page)) || isCameraOrPyramid()))
        return Error::Invalid;

    quint32 w = 0, h = 0;
    quint16 depth = 0, channels = 0, photo = 0, layout = 0, type = 0, orient = 0;
    if (!TIFFGetField(t, TIFFTAG_IMAGEWIDTH, &w) || !TIFFGetField(t, TIFFTAG_IMAGELENGTH, &h)
        || !TIFFGetFieldDefaulted(t, TIFFTAG_BITSPERSAMPLE, &depth)
        || !TIFFGetFieldDefaulted(t, TIFFTAG_SAMPLESPERPIXEL, &channels)
        || !TIFFGetFieldDefaulted(t, TIFFTAG_SAMPLEFORMAT, &type)
        || !TIFFGetField(t, TIFFTAG_PHOTOMETRIC, &photo)
        || !TIFFGetFieldDefaulted(t, TIFFTAG_PLANARCONFIG, &layout)
        || !TIFFGetFieldDefaulted(t, TIFFTAG_ORIENTATION, &orient))
        return Error::Invalid;
    if (!validSize(w, h))
        return Error::TooLarge;
    quint16 compression = 0;
    if (!TIFFGetFieldDefaulted(t, TIFFTAG_COMPRESSION, &compression)
        || !TIFFIsCODECConfigured(compression))
        return Error::Unsupported;
    const bool fp = type == SAMPLEFORMAT_IEEEFP && depth == 32;
    const bool gray = photo == PHOTOMETRIC_MINISBLACK || photo == PHOTOMETRIC_MINISWHITE;
    const bool alpha = channels == (gray ? 2 : 4);
    if ((!fp && (type != SAMPLEFORMAT_UINT || (depth != 8 && depth != 16)))
        || (!gray && photo != PHOTOMETRIC_RGB) || (!alpha && channels != (gray ? 1 : 3))
        || orient < 1 || orient > 8 || layout != PLANARCONFIG_CONTIG
        || TIFFScanlineSize64(t) != quint64(w) * channels * (depth / 8))
        return Error::Unsupported;
    quint16 count = 0;
    quint16 *extras = nullptr;
    bool associated = false;
    if (alpha && TIFFGetField(t, TIFFTAG_EXTRASAMPLES, &count, &extras) && count) {
        if (count != 1 || !extras || extras[0] > EXTRASAMPLE_UNASSALPHA)
            return Error::Unsupported;
        associated = extras[0] == EXTRASAMPLE_ASSOCALPHA;
    }
    image.size = orient > 4 ? QSize(int(h), int(w)) : QSize(int(w), int(h));
    image.bits = depth;
    image.alpha = alpha;
    if (!decode)
        return Error::None;

    QColorSpace profile(fp ? QColorSpace::SRgbLinear : QColorSpace::SRgb);
    quint32 len = 0;
    const char *icc = nullptr;
    if (TIFFGetField(t, TIFFTAG_ICCPROFILE, &len, &icc)) {
        if (!icc || !len || len > 16 * 1024 * 1024)
            return Error::Invalid;
        profile = QColorSpace::fromIccProfile(QByteArray(icc, len));
        if (!profile.isValid())
            return Error::Unsupported;
    }

    const bool graySpace = gray && profile.colorModel() == QColorSpace::ColorModel::Gray;
    if ((graySpace && (fp || alpha))
        || (!graySpace && profile.colorModel() != QColorSpace::ColorModel::Rgb))
        return Error::Unsupported;
    const auto format = graySpace ? QImage::Format_Grayscale16
                        : fp      ? (alpha ? QImage::Format_RGBA32FPx4 : QImage::Format_RGBX32FPx4)
                                  : (alpha ? QImage::Format_RGBA64 : QImage::Format_RGBX64);
    QImage result(int(w), int(h), format);
    if (result.isNull())
        return Error::TooLarge;
    auto unpack = [&](const uchar *src, uchar *dst, quint32 width) {
        for (quint32 x = 0; x < width; ++x) {
            if (fp) {
                const auto *p = reinterpret_cast<const float *>(src) + channels * x;
                auto *d = reinterpret_cast<float *>(dst) + x * 4;
                d[3] = alpha ? p[channels - 1] : 1.f;
                for (int c = 0; c < 3; ++c) {
                    float v = p[gray ? 0 : c];
                    if (photo == PHOTOMETRIC_MINISWHITE)
                        v = 1.f - v;
                    d[c] = associated ? (d[3] > 0 ? v / d[3] : 0.f) : v;
                }
            } else {
                auto value = [&](int c) -> quint16 {
                    const auto index = x * channels + c;
                    return depth == 8 ? quint16(src[index] * 257)
                                      : reinterpret_cast<const quint16 *>(src)[index];
                };
                auto *d = reinterpret_cast<quint16 *>(dst) + (graySpace ? x : x * 4);
                const auto a = alpha ? value(channels - 1) : 65535;
                if (!graySpace)
                    d[3] = quint16(a);
                for (int c = 0; c < (graySpace ? 1 : 3); ++c) {
                    quint32 v = value(gray ? 0 : c);
                    if (photo == PHOTOMETRIC_MINISWHITE)
                        v = 65535 - v;
                    if (associated)
                        v = a ? qMin(65535u, (v * 65535u + a / 2) / a) : 0u;
                    d[c] = quint16(v);
                }
            }
        }
    };
    if (TIFFIsTiled(t)) {
        quint32 tw = 0, th = 0;
        if (!TIFFGetField(t, TIFFTAG_TILEWIDTH, &tw) || !TIFFGetField(t, TIFFTAG_TILELENGTH, &th)
            || !validSize(tw, th))
            return Error::Invalid;
        const quint64 line = quint64(tw) * channels * (depth / 8);
        const auto size = TIFFTileSize64(t);
        if (size > maxBytes || size != line * th)
            return Error::TooLarge;
        QByteArray block(qsizetype(size), Qt::Uninitialized);
        for (quint32 y = 0; y < h; y += th) {
            for (quint32 x = 0; x < w; x += tw) {
                if (TIFFReadTile(t, block.data(), x, y, 0, 0) != qint64(size))
                    return Error::Invalid;
                const auto *src = reinterpret_cast<const uchar *>(block.constData());
                const auto offset = qsizetype(x) * (result.depth() / 8);
                for (quint32 row = 0; row < qMin(th, h - y); ++row)
                    unpack(src + row * line, result.scanLine(int(y + row)) + offset,
                           qMin(tw, w - x));
            }
        }
    } else {
        QByteArray row(qsizetype(TIFFScanlineSize64(t)), Qt::Uninitialized);
        for (quint32 y = 0; y < h; ++y) {
            if (TIFFReadScanline(t, row.data(), y) != 1)
                return Error::Invalid;
            unpack(reinterpret_cast<const uchar *>(row.constData()), result.scanLine(int(y)), w);
        }
    }
    if (orient == 2 || orient == 3 || orient == 7 || orient == 8)
        result.flip(Qt::Horizontal);
    if (orient == 3 || orient == 4 || orient == 5 || orient == 8)
        result.flip(Qt::Vertical);
    if (orient > 4)
        result = result.transformed(QTransform().rotate(90));
    if (result.size() != image.size)
        return Error::Invalid;
    result.setColorSpace(profile);
    image.pixels = std::move(result);
    return Error::None;
}
} // namespace pro::studio
