// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "StudioInternal.h"

#include <QScopeGuard>
#include <QtEndian>
#include <tinyexr.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace pro::studio {
namespace {

struct Message {
    const char *text = nullptr;
    ~Message()
    {
        if (text)
            FreeEXRErrorMessage(text);
    }
};

// Radiance stores the four planes separately when scanline RLE is enabled.
// Decode legacy RGBE literals and repeat markers as well as modern RLE.
bool decodeRow(QFile &file, uchar *row, int width)
{
    uchar mark[4];
    if (file.read(reinterpret_cast<char *>(mark), 4) != 4)
        return false;
    if (width < 8 || width > 32767 || mark[0] != 2 || mark[1] != 2 || (mark[2] & 128)) {
        int shift = 0;
        for (int x = 0; x < width;) {
            if (x && file.read(reinterpret_cast<char *>(mark), 4) != 4)
                return false;
            if (mark[0] == 1 && mark[1] == 1 && mark[2] == 1) {
                if (!x || shift > 24)
                    return false;
                const auto run = quint32(mark[3]) << shift;
                if (run > quint32(width - x))
                    return false;
                for (unsigned i = 0; i < run; ++i, ++x)
                    std::memcpy(row + 4 * x, row + 4 * (x - 1), 4);
                shift += 8;
            } else {
                std::memcpy(row + 4 * x, mark, 4);
                shift = 0;
                ++x;
            }
        }
        return true;
    }
    if (width != (mark[2] << 8) + mark[3])
        return false;
    for (int c = 0; c < 4; ++c) {
        for (int x = 0; x < width;) {
            char code = 0;
            if (!file.getChar(&code) || !code)
                return false;
            const bool repeat = uchar(code) > 128;
            const int n = uchar(code) - (repeat ? 128 : 0);
            if (n > width - x)
                return false;
            char bytes[128];
            const auto needed = repeat ? 1 : n;
            if (file.read(bytes, needed) != needed)
                return false;
            for (int i = 0; i < n; ++i, ++x)
                row[4 * x + c] = uchar(bytes[repeat ? 0 : i]);
        }
    }
    return true;
}

QByteArray encodeRow(const uchar *row, int width)
{
    if (width < 8 || width > 32767)
        return QByteArray(reinterpret_cast<const char *>(row), 4 * width);
    QByteArray bytes;
    bytes.reserve(4 * width + 128);
    bytes.append(char(2)).append(char(2)).append(char(width >> 8)).append(char(width));
    for (int c = 0; c < 4; ++c) {
        int x = 0;
        while (x < width) {
            const auto at = [&](int i) { return char(row[4 * i + c]); };
            int end = x + 1;
            while (end < width && end - x < 127 && at(end) == at(x))
                ++end;
            if (end - x >= 4) {
                bytes.append(char(128 + end - x)).append(at(x));
                x = end;
            } else {
                while (end < width && end - x < 128
                       && (end + 3 >= width || at(end) != at(end + 1) || at(end) != at(end + 2)
                           || at(end) != at(end + 3)))
                    ++end;
                bytes.append(char(end - x));
                while (x < end)
                    bytes.append(at(x++));
            }
        }
    }
    return bytes;
}

} // namespace

// Portable FloatMap stores scanlines bottom first. The sign of the scale
// chooses byte order. A grayscale Pf is expanded to linear RGB on import.
Error readPfm(QFile &file, bool decode, Image &out)
{
    const auto field = [&]() -> QByteArray {
        while (file.pos() < 16384) {
            auto line = file.readLine(1024);
            if (!line.endsWith('\n') || line.contains('\0'))
                return {};
            const auto comment = line.indexOf('#');
            if (comment >= 0)
                line.truncate(comment);
            line = line.simplified();
            if (!line.isEmpty())
                return line;
        }
        return {};
    };
    const auto magic = field();
    if (magic != "PF" && magic != "Pf")
        return Error::Invalid;
    const int channels = magic == "PF" ? 3 : 1;
    const auto dimensions = field().split(' ');
    if (dimensions.size() != 2)
        return Error::Invalid;
    const int w = dimensions[0].toInt(), h = dimensions[1].toInt();
    if (w <= 0 || h <= 0)
        return Error::Invalid;
    if (!validSize(w, h))
        return Error::TooLarge;
    bool valid = false;
    const float scale = field().toFloat(&valid);
    if (!valid || !std::isfinite(scale) || scale == 0)
        return Error::Invalid;
    const auto rowSize = qint64(w) * channels * 4;
    if (file.size() - file.pos() != rowSize * h)
        return Error::Invalid;
    out.size = QSize(w, h);
    out.bits = 32;
    if (!decode)
        return Error::None;
    QImage image(w, h, QImage::Format_RGBX32FPx4);
    if (image.isNull())
        return Error::TooLarge;
    image.setColorSpace(QColorSpace::SRgbLinear);
    QByteArray row(rowSize, Qt::Uninitialized);
    for (int y = h - 1; y >= 0; --y) {
        if (file.read(row.data(), rowSize) != rowSize)
            return Error::Read;
        const char *bytes = row.constData();
        auto *dst = reinterpret_cast<float *>(image.scanLine(y));
        for (int x = 0; x < w; ++x, dst += 4) {
            for (int c = 0; c < channels; ++c, bytes += 4) {
                const auto bits =
                    scale < 0 ? qFromLittleEndian<quint32>(bytes) : qFromBigEndian<quint32>(bytes);
                dst[c] = std::bit_cast<float>(bits) * std::abs(scale);
                if (!std::isfinite(dst[c]))
                    return Error::Unsupported;
            }
            if (channels == 1)
                dst[2] = dst[1] = dst[0];
            dst[3] = 1.f;
        }
    }
    out.pixels = std::move(image);
    return Error::None;
}

Error savePfm(QFile &file, const QImage &pixels)
{
    const auto header = "PF\n" + QByteArray::number(pixels.width()) + " "
                        + QByteArray::number(pixels.height()) + "\n-1.0\n";
    const int rowSize = pixels.width() * 12;
    if (qint64(rowSize) * pixels.height() + header.size() > maxBytes)
        return Error::TooLarge;
    if (file.write(header) != header.size())
        return Error::Write;
    QByteArray row(rowSize, Qt::Uninitialized);
    for (int y = pixels.height() - 1; y >= 0; --y) {
        const auto *src = reinterpret_cast<const float *>(pixels.constScanLine(y));
        char *bytes = row.data();
        for (int x = 0; x < pixels.width(); ++x, src += 4) {
            for (int c = 0; c < 3; ++c, bytes += 4) {
                if (!std::isfinite(src[c]))
                    return Error::Unsupported;
                qToLittleEndian(std::bit_cast<quint32>(src[c]), bytes);
            }
        }
        if (file.write(row) != rowSize)
            return Error::Write;
    }
    return Error::None;
}

Error readHdr(QFile &file, bool decode, Image &out)
{
    const auto first = file.readLine(256).trimmed();
    if (first != "#?RADIANCE" && first != "#?RGBE")
        return Error::Invalid;
    bool format = false;
    for (;;) {
        if (file.atEnd() || file.pos() > 65536)
            return Error::Invalid;
        const auto line = file.readLine(1024).trimmed();
        if (line.isEmpty())
            break;
        if (line.startsWith("FORMAT=")) {
            if (line != "FORMAT=32-bit_rle_rgbe")
                return Error::Unsupported;
            format = true;
        }
    }
    const auto fields = file.readLine(200).simplified().split(' ');
    if (!format || fields.size() != 4 || (fields[0] != "-Y" && fields[0] != "+Y")
        || (fields[2] != "-X" && fields[2] != "+X"))
        return Error::Unsupported;
    const int w = fields[3].toInt(), h = fields[1].toInt();
    if (!validSize(w, h))
        return Error::TooLarge;
    out.size = { w, h };
    out.bits = 32;
    if (!decode)
        return Error::None;
    QImage image(w, h, QImage::Format_RGBX32FPx4);
    if (image.isNull())
        return Error::TooLarge;
    image.setColorSpace(QColorSpace::SRgbLinear);
    std::vector<uchar> rgbe(size_t(w) * 4);
    for (int y = 0; y < h; ++y) {
        if (!decodeRow(file, rgbe.data(), w))
            return Error::Invalid;
        auto *row = reinterpret_cast<float *>(image.scanLine(fields[0] == "-Y" ? y : h - 1 - y));
        for (int x = 0; x < w; ++x) {
            const auto *p = rgbe.data() + 4 * x;
            float *dst = row + 4 * (fields[2] == "+X" ? x : w - 1 - x);
            const float scale = p[3] ? std::ldexp(1.f, int(p[3]) - 136) : 0.f;
            for (int c = 0; c < 3; ++c)
                dst[c] = p[c] * scale;
            dst[3] = 1.f;
        }
    }
    out.pixels = std::move(image);
    return Error::None;
}

Error saveHdr(QFile &file, const QImage &pixels)
{
    const int w = pixels.width(), h = pixels.height();
    const auto header = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " + QByteArray::number(h) + " +X "
                        + QByteArray::number(w) + '\n';
    if (file.write(header) != header.size())
        return Error::Write;
    std::vector<uchar> rgbe(size_t(w) * 4);
    for (int y = 0; y < h; ++y) {
        const auto *row = reinterpret_cast<const float *>(pixels.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const auto *p = row + 4 * x;
            auto *d = rgbe.data() + 4 * x;
            if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2]))
                return Error::Unsupported;
            const float maximum = std::max({ p[0], p[1], p[2] });
            if (maximum < 1e-32f) {
                std::memset(d, 0, 4);
                continue;
            }
            int exponent;
            std::frexp(maximum, &exponent);
            if (exponent > 127)
                return Error::Unsupported;
            const float scale = std::ldexp(1.f, 8 - exponent);
            for (int c = 0; c < 3; ++c)
                d[c] = uchar(qMax(0.f, p[c]) * scale);
            d[3] = uchar(exponent + 128);
        }
        const auto bytes = encodeRow(rgbe.data(), w);
        if (file.write(bytes) != bytes.size())
            return Error::Write;
    }
    return Error::None;
}

Error readExr(QFile &file, bool decode, Image &out)
{
    const auto data = file.readAll();
    const auto *bytes = reinterpret_cast<const uchar *>(data.constData());
    const auto length = size_t(data.size());
    EXRVersion version{};
    if (ParseEXRVersionFromMemory(&version, bytes, length))
        return Error::Invalid;
    if (version.multipart || version.non_image)
        return Error::Unsupported;
    EXRHeader header;
    InitEXRHeader(&header);
    auto guard = qScopeGuard([&] { FreeEXRHeader(&header); });
    Message msg;
    if (ParseEXRHeaderFromMemory(&header, &version, bytes, length, &msg.text))
        return Error::Invalid;
    const auto &window = header.data_window;
    const auto width = qint64(window.max_x) - window.min_x + 1,
               height = qint64(window.max_y) - window.min_y + 1;
    if (!validSize(width, height))
        return Error::TooLarge;
    if (header.chunk_count < 0 || header.chunk_count > maxPixels || header.num_channels < 1
        || header.num_channels > 4 || header.multipart || header.non_image
        || (header.tiled
            && (header.tile_level_mode != 0 || header.tile_size_x < 1 || header.tile_size_y < 1
                || !validSize(header.tile_size_x, header.tile_size_y))))
        return Error::Unsupported;
    int map[] = { -1, -1, -1, -1 };
    for (int c = 0; c < header.num_channels; ++c) {
        const auto &channel = header.channels[c];
        if (channel.x_sampling != 1 || channel.y_sampling != 1
            || (header.pixel_types[c] != TINYEXR_PIXELTYPE_HALF
                && header.pixel_types[c] != TINYEXR_PIXELTYPE_FLOAT))
            return Error::Unsupported;
        header.requested_pixel_types[c] = TINYEXR_PIXELTYPE_FLOAT;
        if (!std::memchr(channel.name, 0, sizeof(channel.name)))
            return Error::Invalid;
        const QByteArrayView name(channel.name);
        if (name == "Y" && header.num_channels <= 2)
            map[0] = map[1] = map[2] = c;
        else if (name == "R")
            map[0] = c;
        else if (name == "G")
            map[1] = c;
        else if (name == "B")
            map[2] = c;
        else if (name == "A")
            map[3] = c;
        else
            return Error::Unsupported;
    }
    if (map[0] < 0 || map[1] < 0 || map[2] < 0)
        return Error::Unsupported;
    out.alpha = map[3] >= 0;
    out.size = QSize(int(width), int(height));
    out.bits = 32;
    if (!decode)
        return Error::None;

    QColorSpace profile(QColorSpace::SRgbLinear);
    for (int i = 0; i < header.num_custom_attributes; ++i) {
        const auto &a = header.custom_attributes[i];
        if (std::memchr(a.name, 0, sizeof(a.name)) && QByteArrayView(a.name) == "chromaticities"
            && a.size == 32 && a.value) {
            float v[8];
            std::memcpy(v, a.value, 32);
            profile = QColorSpace(QPointF(v[6], v[7]), QPointF(v[0], v[1]), QPointF(v[2], v[3]),
                                  QPointF(v[4], v[5]), QColorSpace::TransferFunction::Linear);
            if (!profile.isValid())
                return Error::Unsupported;
        }
    }
    EXRImage image;
    InitEXRImage(&image);
    auto cleanup = qScopeGuard([&] { FreeEXRImage(&image); });
    Message load;
    if (LoadEXRImageFromMemory(&image, &header, bytes, length, &load.text) || image.width != width
        || image.height != height || image.num_channels != header.num_channels)
        return Error::Invalid;
    QImage result(out.size, out.alpha ? QImage::Format_RGBA32FPx4 : QImage::Format_RGBX32FPx4);
    if (result.isNull())
        return Error::TooLarge;
    result.setColorSpace(profile);
    auto copy = [&](uchar **planes, int left, int top, int w, int h, int stride) {
        if (!planes || left < 0 || top < 0 || w < 1 || h < 1 || w > stride
            || left + qint64(w) > width || top + qint64(h) > height)
            return false;
        for (int c = 0; c < image.num_channels; ++c)
            if (!planes[c])
                return false;
        for (int y = 0; y < h; ++y) {
            auto *row = reinterpret_cast<float *>(result.scanLine(top + y)) + 4 * left;
            for (int x = 0; x < w; ++x)
                for (int c = 0; c < 4; ++c)
                    row[4 * x + c] =
                        map[c] < 0 ? 1.f
                                   : reinterpret_cast<float *>(planes[map[c]])[y * stride + x];
        }
        return true;
    };
    if (header.tiled) {
        const int tw = header.tile_size_x, th = header.tile_size_y;
        const int nx = (int(width) + tw - 1) / tw, ny = (int(height) + th - 1) / th;
        if (!image.tiles || image.num_tiles != nx * ny)
            return Error::Invalid;
        std::vector<bool> seen(size_t(image.num_tiles));
        for (int i = 0; i < image.num_tiles; ++i) {
            const auto &t = image.tiles[i];
            if (t.offset_x < 0 || t.offset_x >= nx || t.offset_y < 0 || t.offset_y >= ny)
                return Error::Invalid;
            const int left = t.offset_x * tw, top = t.offset_y * th,
                      slot = t.offset_y * nx + t.offset_x;
            if (seen[slot] || t.width != qMin(tw, int(width) - left)
                || t.height != qMin(th, int(height) - top)
                || !copy(t.images, left, top, t.width, t.height, tw))
                return Error::Invalid;
            seen[slot] = true;
        }
    } else if (!copy(image.images, 0, 0, int(width), int(height), int(width))) {
        return Error::Invalid;
    }
    out.pixels = std::move(result);
    return Error::None;
}

Error saveExr(QFile &file, const QImage &pixels)
{
    const int count = pixels.hasAlphaChannel() ? 4 : 3;
    EXRHeader header;
    InitEXRHeader(&header);
    header.compression_type = TINYEXR_COMPRESSIONTYPE_ZIP;
    header.num_channels = count;
    int types[] = { TINYEXR_PIXELTYPE_FLOAT, TINYEXR_PIXELTYPE_FLOAT, TINYEXR_PIXELTYPE_FLOAT,
                    TINYEXR_PIXELTYPE_FLOAT };
    EXRChannelInfo channels[4]{};
    header.channels = channels;
    header.pixel_types = types;
    header.requested_pixel_types = types;
    EXRImage image;
    InitEXRImage(&image);
    image.width = pixels.width();
    image.height = pixels.height();
    image.num_channels = count;
    std::vector<float> storage[4];
    uchar *planes[4]{};
    image.images = planes;
    for (int i = 0; i < count; ++i) {
        const int channel = count - 1 - i;
        channels[i].name[0] = "RGBA"[channel];
        channels[i].x_sampling = channels[i].y_sampling = 1;
        channels[i].pixel_type = TINYEXR_PIXELTYPE_FLOAT;
        auto &values = storage[i];
        values.resize(size_t(image.width) * image.height);
        planes[i] = reinterpret_cast<uchar *>(values.data());
        for (int y = 0; y < image.height; ++y) {
            const auto *line = reinterpret_cast<const float *>(pixels.constScanLine(y));
            for (int x = 0; x < image.width; ++x)
                values[size_t(y) * image.width + x] = line[4 * x + channel];
        }
    }
    uchar *data = nullptr;
    Message msg;
    const auto size = SaveEXRImageToMemory(&image, &header, &data, &msg.text);
    auto cleanup = qScopeGuard([&] { std::free(data); });
    if (!data || !size)
        return Error::Write;
    if (size > maxBytes)
        return Error::TooLarge;
    return file.write(reinterpret_cast<const char *>(data), qint64(size)) == qint64(size)
               ? Error::None
               : Error::Write;
}
} // namespace pro::studio
