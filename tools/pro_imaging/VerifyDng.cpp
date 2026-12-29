// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Dng.h"

#include <QFile>
#include <QFileInfo>

#include <cmath>
#include <cstring>
#include <memory>

namespace pro {
namespace {

bool completeStrip(LibRaw &raw, const QFileInfo &file)
{
    // The writer puts a single 16-bit strip at EOF. Check the TIFF fields read
    // by LibRaw as well as the samples: its lossless JPEG decoder may succeed
    // when a truncated stream ends just before the JPEG end-of-image marker.
    const auto &strip = raw.get_internal_data_pointer()->unpacker_data;
    if (strip.tiff_samples != 1 || strip.tiff_bps != 16 || strip.data_offset <= 0
        || strip.data_size <= 0 || strip.data_size != file.size() - strip.data_offset)
        return false;
    if (strip.tiff_compress == 1) {
        const auto &s = raw.imgdata.sizes;
        return strip.data_size == qint64(s.raw_width) * s.raw_height * 2;
    }
    QFile input(file.filePath());
    return strip.tiff_compress == 7 && strip.data_size >= 2 && input.open(QIODevice::ReadOnly)
           && input.seek(file.size() - 2) && input.read(2) == "\xff\xd9";
}

bool sameGeometry(const libraw_image_sizes_t &a, const libraw_image_sizes_t &b)
{
    return a.raw_width == b.raw_width && a.raw_height == b.raw_height
           && a.left_margin == b.left_margin && a.top_margin == b.top_margin && a.width == b.width
           && a.height == b.height && a.flip == b.flip;
}

bool sameCalibration(const libraw_colordata_t &source, const libraw_colordata_t &dng)
{
    // Compare the actual DNG tags. LibRaw's processed camera matrix can instead
    // come from its built-in camera table even when a file has missing metadata.
    const auto &matrix = dng.dng_color[0];
    const auto &levels = dng.dng_levels;
    if (matrix.illuminant != LIBRAW_WBI_D65 || levels.dng_whitelevel[0] != source.maximum
        || !dng.UniqueCameraModel[0])
        return false;
    for (int i = 0; i < 3; ++i) {
        // The writer stores these floating-point values as TIFF rationals.
        const double neutral = double(source.cam_mul[1]) / source.cam_mul[i];
        if (!(neutral > 0 && std::abs(neutral - levels.asshotneutral[i]) <= 0.00001))
            return false;
        for (int j = 0; j < 3; ++j)
            if (!(std::abs(source.cam_xyz[i][j] - matrix.colormatrix[i][j]) <= 0.00001f))
                return false;
    }
    return true;
}

bool sameMosaic(LibRaw &source, LibRaw &decoded)
{
    const auto &s = source.imgdata;
    const auto &d = decoded.imgdata;
    const bool xtrans = s.idata.filters == LIBRAW_XTRANS;
    if ((d.idata.filters == LIBRAW_XTRANS) != xtrans || !d.idata.filters || d.idata.colors != 3)
        return false;
    const unsigned period = xtrans ? 6 : 2;
    const auto &black = s.color.cblack;
    const auto &levels = d.color.dng_levels;
    if (levels.dng_cblack[4] != period || levels.dng_cblack[5] != period
        || quint64(black[4]) * black[5] > LIBRAW_CBLACK_SIZE - 6)
        return false;
    for (unsigned y = 0; y < period; ++y) {
        for (unsigned x = 0; x < period; ++x) {
            const int before = source.COLOR(y, x);
            const int after = decoded.COLOR(y, x);
            // DNG uses the same plane for both greens but black levels can differ.
            if (before < 0 || before > 3 || after < 0 || after > 3
                || (before == 3 ? 1 : before) != (after == 3 ? 1 : after))
                return false;
            quint64 expected = quint64(s.color.black) + black[before];
            if (black[4] && black[5])
                expected += black[6 + (y % black[4]) * black[5] + (x % black[5])];
            if (expected != levels.dng_cblack[6 + y * period + x])
                return false;
        }
    }
    return true;
}

bool sameSamples(const libraw_rawdata_t &source, const libraw_rawdata_t &decoded)
{
    const size_t rowBytes = size_t(source.sizes.raw_width) * sizeof(ushort);
    if (!source.raw_image || !decoded.raw_image || rowBytes == 0
        || source.sizes.raw_pitch < rowBytes || decoded.sizes.raw_pitch < rowBytes
        || !sameGeometry(source.sizes, decoded.sizes))
        return false;
    // Check the entire sensor raster, including masked margins, but skip allocation
    // padding. A decompressor may use a different row pitch from the native loader.
    const auto *a = reinterpret_cast<const unsigned char *>(source.raw_image);
    const auto *b = reinterpret_cast<const unsigned char *>(decoded.raw_image);
    for (size_t y = 0; y < source.sizes.raw_height; ++y)
        if (std::memcmp(a + y * source.sizes.raw_pitch, b + y * decoded.sizes.raw_pitch, rowBytes))
            return false;
    return true;
}

} // namespace

Error verifyDng(const QString &path, LibRaw &source)
{
    const QFileInfo file(path);
    const auto &s = source.imgdata;
    if (!file.isFile() || file.isSymLink() || file.size() <= 0 || file.size() > maxBytes
        || !s.rawdata.raw_image || source.error_count())
        return Error::Verify;

    auto raw = std::make_unique<LibRaw>();
    auto &d = raw->imgdata;
    d.rawparams.max_raw_memory_mb = 768;
    if (raw->open_file(path.toStdWString().c_str()) != LIBRAW_SUCCESS || !d.idata.dng_version
        || d.idata.raw_count != 1 || d.idata.maker_index != s.idata.maker_index
        || std::strncmp(s.idata.model, d.idata.model, sizeof(s.idata.model)) != 0
        || qint64(d.sizes.raw_width) * d.sizes.raw_height > maxPixels
        || !sameGeometry(s.sizes, d.sizes) || !completeStrip(*raw, file))
        return Error::Verify;
    if (raw->unpack() != LIBRAW_SUCCESS || raw->error_count() || !sameCalibration(s.color, d.color)
        || !sameMosaic(source, *raw) || !sameSamples(s.rawdata, d.rawdata))
        return Error::Verify;
    return Error::None;
}

} // namespace pro
