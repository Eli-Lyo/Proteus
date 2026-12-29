// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "StudioInternal.h"

#include <memory>
#include <openjpeg.h>

namespace pro::studio {
namespace {

using Stream = std::unique_ptr<opj_stream_t, decltype(&opj_stream_destroy)>;
using Codec = std::unique_ptr<opj_codec_t, decltype(&opj_destroy_codec)>;
using Raster = std::unique_ptr<opj_image_t, decltype(&opj_image_destroy)>;

Stream streamFor(QFile &file, bool reading)
{
    Stream stream(opj_stream_default_create(reading), opj_stream_destroy);
    if (!stream)
        return stream;
    opj_stream_set_user_data(stream.get(), &file, nullptr);
    opj_stream_set_user_data_length(stream.get(), OPJ_UINT64(file.size()));
    opj_stream_set_read_function(
        stream.get(), [](void *buf, OPJ_SIZE_T n, void *data) -> OPJ_SIZE_T {
            const auto got = static_cast<QFile *>(data)->read(static_cast<char *>(buf), qint64(n));
            return got <= 0 ? OPJ_SIZE_T(-1) : OPJ_SIZE_T(got);
        });
    opj_stream_set_write_function(
        stream.get(), [](void *buf, OPJ_SIZE_T n, void *data) -> OPJ_SIZE_T {
            auto &io = *static_cast<QFile *>(data);
            if (n > OPJ_SIZE_T(maxBytes - io.pos()))
                return OPJ_SIZE_T(-1);
            const auto written = io.write(static_cast<char *>(buf), qint64(n));
            return written <= 0 ? OPJ_SIZE_T(-1) : OPJ_SIZE_T(written);
        });
    opj_stream_set_skip_function(stream.get(), [](OPJ_OFF_T n, void *data) -> OPJ_OFF_T {
        auto &io = *static_cast<QFile *>(data);
        const auto pos = io.pos();
        return n >= -pos && n <= maxBytes - pos && io.seek(pos + n) ? n : -1;
    });
    opj_stream_set_seek_function(stream.get(), [](OPJ_OFF_T n, void *data) -> OPJ_BOOL {
        return n >= 0 && n <= maxBytes && static_cast<QFile *>(data)->seek(n);
    });
    return stream;
}

} // namespace

Error readJp2(QFile &file, bool raw, bool decode, Image &out)
{
    auto stream = streamFor(file, true);
    Codec codec(opj_create_decompress(raw ? OPJ_CODEC_J2K : OPJ_CODEC_JP2), opj_destroy_codec);
    opj_dparameters_t params;
    opj_set_default_decoder_parameters(&params);
    if (!stream || !codec || !opj_setup_decoder(codec.get(), &params)
        || !opj_decoder_set_strict_mode(codec.get(), OPJ_TRUE))
        return Error::Invalid;
    opj_image_t *first = nullptr;
    const bool header = opj_read_header(stream.get(), codec.get(), &first);
    Raster img(first, opj_image_destroy);
    if (!header || !img || img->x1 <= img->x0 || img->y1 <= img->y0)
        return Error::Invalid;
    const auto w = img->x1 - img->x0;
    const auto h = img->y1 - img->y0;
    if (!validSize(w, h))
        return Error::TooLarge;
    const auto count = img->numcomps;
    if (count < 1 || count > 4)
        return Error::Unsupported;
    const bool alpha = count == 2 || count == 4;
    const bool gray = count <= 2;
    const auto bits = img->comps[0].prec;
    if (!bits || bits > 16)
        return Error::Unsupported;
    for (unsigned i = 0; i < count; ++i) {
        const auto &c = img->comps[i];
        if (c.w != w || c.h != h || c.dx != 1 || c.dy != 1 || c.prec != bits || c.sgnd)
            return Error::Unsupported;
    }
    out.size = QSize(int(w), int(h));
    out.alpha = alpha;
    out.bits = bits > 8 ? 16 : 8;
    if (!decode)
        return Error::None;
    if (!opj_decode(codec.get(), stream.get(), img.get())
        || !opj_end_decompress(codec.get(), stream.get()))
        return Error::Invalid;
    if (img->numcomps != count
        || (img->color_space != OPJ_CLRSPC_SRGB && img->color_space != OPJ_CLRSPC_GRAY
            && img->color_space != OPJ_CLRSPC_UNSPECIFIED
            && img->color_space != OPJ_CLRSPC_UNKNOWN))
        return Error::Unsupported;
    for (unsigned i = 0; i < count; ++i) {
        const auto &c = img->comps[i];
        if (!c.data || c.w != w || c.h != h || c.prec != bits || c.sgnd || c.alpha > 1)
            return Error::Invalid;
    }
    QColorSpace profile(QColorSpace::SRgb);
    if (img->icc_profile_buf) {
        if (!img->icc_profile_len || img->icc_profile_len > 16 * 1024 * 1024)
            return Error::Unsupported;
        profile = QColorSpace::fromIccProfile(
            QByteArray(reinterpret_cast<const char *>(img->icc_profile_buf), img->icc_profile_len));
        if (!profile.isValid() || profile.colorModel() != QColorSpace::ColorModel::Rgb)
            return Error::Unsupported;
    }
    QImage result(out.size, alpha ? QImage::Format_RGBA64 : QImage::Format_RGBX64);
    if (result.isNull())
        return Error::TooLarge;
    result.setColorSpace(profile);
    const auto maximum = (1u << bits) - 1;
    for (quint32 y = 0; y < h; ++y) {
        auto *row = reinterpret_cast<quint16 *>(result.scanLine(int(y)));
        for (quint32 x = 0; x < w; ++x) {
            for (unsigned c = 0; c < 4; ++c) {
                if (c == 3 && !alpha) {
                    row[4 * x + c] = 65535;
                    continue;
                }
                const auto &component = img->comps[c == 3 ? count - 1 : gray ? 0u : c];
                const auto v = unsigned(component.data[y * w + x]);
                if (v > maximum)
                    return Error::Invalid;
                row[4 * x + c] = quint16((v * 65535u + maximum / 2) / maximum);
            }
        }
    }
    out.pixels = std::move(result);
    return Error::None;
}

Error saveJp2(QFile &file, bool raw, const QImage &pixels)
{
    const auto width = unsigned(pixels.width());
    const auto height = unsigned(pixels.height());
    const auto count = pixels.hasAlphaChannel() ? 4u : 3u;
    opj_image_cmptparm_t components[4]{};
    for (auto &c : components) {
        c.w = width;
        c.h = height;
        c.dx = c.dy = 1;
        c.prec = 16;
    }
    Raster img(opj_image_create(count, components, OPJ_CLRSPC_SRGB), opj_image_destroy);
    if (!img)
        return Error::TooLarge;
    img->x1 = width;
    img->y1 = height;
    if (count == 4)
        img->comps[3].alpha = 1;
    for (unsigned y = 0; y < height; ++y) {
        const auto *row = reinterpret_cast<const quint16 *>(pixels.constScanLine(int(y)));
        for (unsigned x = 0; x < width; ++x)
            for (unsigned c = 0; c < count; ++c)
                img->comps[c].data[y * width + x] = row[4 * x + c];
    }
    auto stream = streamFor(file, false);
    Codec codec(opj_create_compress(raw ? OPJ_CODEC_J2K : OPJ_CODEC_JP2), opj_destroy_codec);
    opj_cparameters_t params;
    opj_set_default_encoder_parameters(&params);
    params.tcp_numlayers = 1;
    params.tcp_rates[0] = 0;
    params.cp_disto_alloc = 1;
    params.irreversible = 0;
    params.numresolution = 1;
    for (auto n = qMin(width, height); n >= 2 && params.numresolution < 6; n >>= 1)
        ++params.numresolution;
    params.tcp_mct = 1;
    params.tile_size_on = OPJ_TRUE;
    params.cp_tdx = params.cp_tdy = 1024;
    if (!stream || !codec || !opj_setup_encoder(codec.get(), &params, img.get())
        || !opj_start_compress(codec.get(), img.get(), stream.get())
        || !opj_encode(codec.get(), stream.get()) || !opj_end_compress(codec.get(), stream.get()))
        return Error::Write;
    return Error::None;
}
} // namespace pro::studio
