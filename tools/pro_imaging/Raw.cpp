// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Dng.h"

#include <QColorSpace>
#include <QFile>

#include <utility>

using namespace Qt::StringLiterals;

namespace pro {
namespace {

Error rawError(int code)
{
    switch (code) {
    case LIBRAW_FILE_UNSUPPORTED:
    case LIBRAW_NOT_IMPLEMENTED:
        return Error::Unsupported;
    case LIBRAW_TOO_BIG:
    case LIBRAW_MEMPOOL_OVERFLOW:
    case LIBRAW_UNSUFFICIENT_MEMORY:
        return Error::TooLarge;
    case LIBRAW_IO_ERROR:
        return Error::Read;
    default:
        return Error::Invalid;
    }
}

// LibRaw can recognize formats outside the extension's allowlist, including some
// headerless dumps by size. Require both the expected container and its metadata.
bool matchesRaw(const QString &suffix, const QByteArray &header, const libraw_iparams_t &camera)
{
    const bool tiff = header.startsWith(QByteArrayView("II\x2a\0", 4))
                      || header.startsWith(QByteArrayView("MM\0\x2a", 4));
    const auto maker = camera.maker_index;
    if (camera.dng_version)
        return suffix == u"dng"_s && tiff;
    if (suffix == u"cr3"_s)
        return maker == LIBRAW_CAMERAMAKER_Canon && header.mid(4, 8) == "ftypcrx ";
    if (suffix == u"raf"_s)
        return maker == LIBRAW_CAMERAMAKER_Fujifilm && header.startsWith("FUJIFILMCCD-RAW");
    if (suffix == u"orf"_s)
        return (maker == LIBRAW_CAMERAMAKER_Olympus || maker == LIBRAW_CAMERAMAKER_OmDigital)
               && (header.startsWith("IIRO") || header.startsWith("IIRS")
                   || header.startsWith("MMOR") || tiff);
    if (suffix == u"rw2"_s)
        return maker == LIBRAW_CAMERAMAKER_Panasonic
               && (header.startsWith(QByteArrayView("IIU\0", 4)) || tiff);
    if (!tiff)
        return false;
    if (suffix == u"cr2"_s)
        return maker == LIBRAW_CAMERAMAKER_Canon && header.mid(8, 4) == QByteArrayView("CR\2\0", 4);
    return (suffix == u"nef"_s && maker == LIBRAW_CAMERAMAKER_Nikon)
           || (suffix == u"arw"_s && maker == LIBRAW_CAMERAMAKER_Sony)
           || (suffix == u"pef"_s && maker == LIBRAW_CAMERAMAKER_Pentax)
           || (suffix == u"srw"_s && maker == LIBRAW_CAMERAMAKER_Samsung);
}

} // namespace

Error readRaw(const QString &path, const QString &suffix, bool decode, Image &out,
              const QString &dngDestination, QSize expected)
{
    out = {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Error::Read;
    if (file.size() > maxBytes)
        return Error::TooLarge;
    const auto header = file.read(16);
    if (header.size() < 16)
        return Error::Invalid;

    LibRaw raw;
    auto &data = raw.imgdata;
    data.rawparams.max_raw_memory_mb = 768;
    data.params.use_camera_wb = 1;
    data.params.output_color = 1; // sRGB primaries, with the sRGB transfer curve below.
    data.params.gamm[0] = 1.0 / 2.4;
    data.params.gamm[1] = 12.92;
    data.params.output_bps = 16;
    if (const int code = raw.open_file(path.toStdWString().c_str()))
        return rawError(code);
    if (!data.idata.raw_count || !matchesRaw(suffix, header, data.idata))
        return Error::Unsupported;
    if (qint64(data.sizes.raw_width) * data.sizes.raw_height > maxPixels)
        return Error::TooLarge;

    // Account for camera rotation, Fuji geometry and non-square pixels before
    // allocating the image. LibRaw applies this orientation in copy_mem_image.
    int width, height, colors, bits;
    raw.get_mem_image_format(&width, &height, &colors, &bits);
    if (width <= 0 || height <= 0)
        return Error::Invalid;
    if (qint64(width) * height > maxPixels)
        return Error::TooLarge;
    out.size = QSize(width, height);
    out.bits = 16;
    out.dngExport = !data.idata.dng_version && supportsDng(raw);
    if (!dngDestination.isEmpty() && (!out.dngExport || !decode || expected != out.size))
        return Error::Unsupported;
    if (!decode)
        return Error::None;

    // Always unpack sensor data. A missing decoder must not fall back to a preview.
    if (const int code = raw.unpack())
        return rawError(code);
    if (raw.error_count())
        return Error::Invalid;
    if (!dngDestination.isEmpty()) {
        // Preserve native sensor samples. No development, rotation, white balance
        // or sRGB transfer is applied to this path.
        const auto written = writeDng(dngDestination, raw);
        if (written != Error::None)
            return written;
        return verifyDng(dngDestination, raw);
    }
    if (const int code = raw.dcraw_process())
        return rawError(code);
    raw.get_mem_image_format(&width, &height, &colors, &bits);
    if (out.size != QSize(width, height) || bits != 16 || (colors != 1 && colors != 3))
        return Error::Unsupported;

    const auto format = colors == 1 ? QImage::Format_Grayscale16 : QImage::Format_RGBX64;
    QImage pixels(out.size, format);
    if (pixels.isNull())
        return Error::TooLarge;
    if (const int code = raw.copy_mem_image(pixels.bits(), int(pixels.bytesPerLine()), 0))
        return rawError(code);
    if (colors == 3) {
        // Expand each RGB16 row backwards in its final buffer. Avoid a second
        // full-size allocation for LibRaw's packed RGB output.
        for (int y = 0; y < height; ++y) {
            auto *row = reinterpret_cast<quint16 *>(pixels.scanLine(y));
            for (int x = width - 1; x >= 0; --x) {
                row[4 * x + 3] = 65535;
                row[4 * x + 2] = row[3 * x + 2];
                row[4 * x + 1] = row[3 * x + 1];
                row[4 * x] = row[3 * x];
            }
        }
    }
    const QColorSpace srgb(QColorSpace::SRgb);
    pixels.setColorSpace(colors == 1 ? QColorSpace(srgb.whitePoint(), srgb.transferFunction())
                                     : srgb);
    out.pixels = std::move(pixels);
    return Error::None;
}

} // namespace pro
