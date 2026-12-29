// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "IconFormats.h"

#include <QBuffer>
#include <QColorSpace>
#include <QFile>
#include <QPainter>
#include <QScopeGuard>
#include <QtEndian>

#include <array>
#include <cstring>

using namespace Qt::StringLiterals;

namespace pro {
namespace {

struct Tga {
    int width;
    int height;
    int bytes;
    int descriptor;
    bool grayscale;
    bool alpha;
    bool premultiplied = false;

    QRgb unpack(const uchar *src) const
    {
        if (grayscale)
            return qRgba(src[0], src[0], src[0], alpha ? src[1] : 255);
        if (bytes == 2) {
            const auto pixel = qFromLittleEndian<quint16>(src);
            const auto expand = [](int v) {
                const int value = v & 31;
                return (value << 3) | (value >> 2);
            };
            return qRgba(expand(pixel >> 10), expand(pixel >> 5), expand(pixel),
                         alpha && !(pixel & 0x8000) ? 0 : 255);
        }
        const auto color = qRgba(src[2], src[1], src[0], alpha ? src[3] : 255);
        return premultiplied ? qUnpremultiply(color) : color;
    }

    Error readPixels(const uchar *src, const uchar *end, bool rle, bool decode, Image &out) const
    {
        out.size = QSize(width, height);
        out.bits = 8;
        out.alpha = alpha;
        const int count = width * height;
        if (decode) {
            out.pixels = QImage(out.size, alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
            if (out.pixels.isNull())
                return Error::TooLarge;
            out.pixels.setColorSpace(QColorSpace::SRgb);
        }
        auto *dst = decode ? reinterpret_cast<QRgb *>(out.pixels.bits()) : nullptr;
        int index = 0;
        while (index < count) {
            if (src >= end)
                return Error::Invalid;
            const int header = rle ? *src++ : 0;
            const int run = rle ? (header & 127) + 1 : count;
            const bool repeat = (header & 128) != 0;
            const int needed = (repeat ? 1 : run) * bytes;
            if (run > count - index || needed > end - src)
                return Error::Invalid;
            if (dst) {
                // Both axes have an independent origin flag. Some older RLE
                // producers allow packets that continue into the next row.
                for (int i = 0; i < run; ++i) {
                    const int row = (index + i) / width;
                    const int col = (index + i) % width;
                    const int y = descriptor & 32 ? row : height - 1 - row;
                    const int x = descriptor & 16 ? width - 1 - col : col;
                    dst[y * width + x] = unpack(src + (repeat ? 0 : i * bytes));
                }
            }
            index += run;
            src += needed;
        }
        return Error::None;
    }
};

Error readTga(const uchar *data, qint64 size, bool decode, Image &out)
{
    if (size < 18)
        return Error::Invalid;
    const bool gray = data[2] == 3 || data[2] == 11;
    const int depth = data[16], descriptor = data[17], attributes = descriptor & 15;
    if (data[1] != 0 || (descriptor & 0xc0) || (!gray && data[2] != 2 && data[2] != 10))
        return Error::Unsupported;
    if (gray ? depth != 8 && depth != 16 : depth != 16 && depth != 24 && depth != 32)
        return Error::Unsupported;
    const int alphaBits = gray ? depth - 8 : depth == 16 ? 1 : depth - 24;
    if (attributes && attributes != alphaBits)
        return Error::Unsupported;
    Tga tga{ qFromLittleEndian<quint16>(data + 12),
             qFromLittleEndian<quint16>(data + 14),
             depth / 8,
             descriptor,
             gray,
             attributes > 0 };
    if (!tga.width || !tga.height || size <= 18 + data[0])
        return Error::Invalid;
    if (qint64(tga.width) * tga.height > maxPixels)
        return Error::TooLarge;
    const int start = 18 + data[0]; // optional image ID
    qint64 end = size;
    if (size >= 26 && !std::memcmp(data + size - 18, "TRUEVISION-XFILE.", 18)) {
        const auto footer = size - 26;
        end = footer;
        const auto extension = qFromLittleEndian<quint32>(data + footer);
        const auto developer = qFromLittleEndian<quint32>(data + footer + 4);
        if (developer) {
            if (developer >= footer)
                return Error::Invalid;
            end = developer;
        }
        if (extension) {
            if (extension + 495LL > footer || qFromLittleEndian<quint16>(data + extension) < 495)
                return Error::Invalid;
            const auto attributeType = data[extension + 494];
            if (attributeType > 4 || (attributeType > 1 && !alphaBits))
                return Error::Unsupported;
            tga.alpha = attributeType > 1;
            tga.premultiplied = attributeType == 4;
            end = qMin<qint64>(end, extension);
        }
    }
    if (end <= start)
        return Error::Invalid;
    return tga.readPixels(data + start, data + end, data[2] >= 10, decode, out);
}

bool writeTga(QFile &file, const QImage &pixels)
{
    const int bytes = pixels.hasAlphaChannel() ? 4 : 3;
    std::array<uchar, 18> header{};
    header[2] = 2; // true color, uncompressed
    qToLittleEndian(quint16(pixels.width()), header.data() + 12);
    qToLittleEndian(quint16(pixels.height()), header.data() + 14);
    header[16] = uchar(bytes * 8);
    header[17] = bytes == 4 ? 0x28 : 0x20; // top left, straight alpha if present
    if (file.write(reinterpret_cast<const char *>(header.data()), 18) != 18)
        return false;
    QByteArray line(pixels.width() * bytes, Qt::Uninitialized);
    for (int y = 0; y < pixels.height(); ++y) {
        const auto *src = reinterpret_cast<const QRgb *>(pixels.constScanLine(y));
        auto *dest = reinterpret_cast<uchar *>(line.data());
        for (int x = 0; x < pixels.width(); ++x) {
            *dest++ = uchar(qBlue(src[x]));
            *dest++ = uchar(qGreen(src[x]));
            *dest++ = uchar(qRed(src[x]));
            if (bytes == 4)
                *dest++ = uchar(qAlpha(src[x]));
        }
        if (file.write(line) != line.size())
            return false;
    }
    return file.write("\0\0\0\0\0\0\0\0TRUEVISION-XFILE.", 26) == 26;
}

struct IconEntry {
    const char *type;
    int size;
};

// ICNS stores Retina assets separately from ordinary assets with the same
// physical dimensions. Each payload is a complete, independent PNG.
constexpr IconEntry icons[] = { { "icp4", 16 },  { "icp5", 32 },  { "ic11", 32 },  { "icp6", 64 },
                                { "ic12", 64 },  { "ic07", 128 }, { "ic08", 256 }, { "ic13", 256 },
                                { "ic09", 512 }, { "ic14", 512 }, { "ic10", 1024 } };

bool staticPng(const uchar *data, int length, int side)
{
    if (length < 45 || qFromBigEndian<quint32>(data + 8) != 13 || std::memcmp(data + 12, "IHDR", 4)
        || qFromBigEndian<quint32>(data + 16) != quint32(side)
        || qFromBigEndian<quint32>(data + 20) != quint32(side))
        return false;
    int pos = 8;
    while (pos <= length - 12) {
        const auto chunk = qFromBigEndian<quint32>(data + pos);
        if (chunk > quint32(length - pos - 12) || !std::memcmp(data + pos + 4, "acTL", 4))
            return false;
        if (!std::memcmp(data + pos + 4, "IEND", 4))
            return chunk == 0 && pos + 12 == length;
        pos += int(chunk) + 12;
    }
    return false;
}

Error readIcns(const uchar *data, qint64 size, bool decode, Image &out, bool verify)
{
    if (size < 16 || std::memcmp(data, "icns", 4) || qFromBigEndian<quint32>(data + 4) != size)
        return Error::Invalid;
    int entries = 0;
    int found = 0;
    QImage largest;
    for (qint64 pos = 8; pos < size;) {
        if (++entries > 1024)
            return Error::TooLarge;
        if (size - pos < 8)
            return Error::Invalid;
        const auto *record = data + pos;
        const auto bytes = qFromBigEndian<quint32>(record + 4);
        if (bytes < 8 || bytes > size - pos)
            return Error::Invalid;
        pos += bytes;
        const auto *src = record + 8;
        const int length = int(bytes - 8);
        if (length < 8 || std::memcmp(src, "\x89PNG\r\n\x1a\n", 8))
            continue; // Metadata, legacy Mac icons and JPEG 2000 are outside this reader.
        for (const auto &entry : icons) {
            if (std::memcmp(entry.type, record, 4))
                continue;
            if (length > (16 << 20) || ++found > 64)
                return Error::TooLarge;
            if (!staticPng(src, length, entry.size))
                return Error::Invalid;
            const auto image = QImage::fromData(src, length, "PNG");
            if (image.size() != QSize(entry.size, entry.size))
                return Error::Invalid;
            if (entry.size > largest.width())
                largest = image;
            break;
        }
    }
    if (verify && (found != int(std::size(icons)) || entries != found))
        return Error::Verify;
    if (largest.isNull())
        return Error::Unsupported;
    out.size = largest.size();
    out.alpha = largest.hasAlphaChannel();
    out.bits = largest.depth() > 32 || largest.format() == QImage::Format_Grayscale16 ? 16 : 8;
    if (decode) {
        if (!largest.colorSpace().isValid())
            largest.setColorSpace(QColorSpace::SRgb);
        out.pixels = largest;
    }
    return Error::None;
}

bool writeIcns(QFile &file, const QImage &pixels, QImage &largest)
{
    QByteArray content("icns\0\0\0\0", 8);
    QByteArray png;
    for (const auto &entry : icons) {
        const int side = entry.size;
        if (largest.width() != side) {
            largest = QImage(side, side, QImage::Format_ARGB32);
            if (largest.isNull())
                return false;
            largest.fill(Qt::transparent);
            largest.setColorSpace(QColorSpace::SRgb);
            const auto size =
                pixels.size().scaled(side, side, Qt::KeepAspectRatio).expandedTo({ 1, 1 });
            const auto scaled =
                pixels.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            if (scaled.isNull())
                return false;
            QPainter painter(&largest);
            painter.setCompositionMode(QPainter::CompositionMode_Source);
            painter.drawImage((side - size.width()) / 2, (side - size.height()) / 2, scaled);
            painter.end();
            png.clear();
            QBuffer buffer(&png);
            if (!buffer.open(QIODevice::WriteOnly) || !largest.save(&buffer, "PNG"))
                return false;
        }
        content.append(entry.type, 4);
        const auto bytes = qToBigEndian(quint32(8 + png.size()));
        content.append(reinterpret_cast<const char *>(&bytes), 4);
        content.append(png);
    }
    qToBigEndian(quint32(content.size()), content.data() + 4);
    return file.write(content) == content.size();
}

Error read(const QString &path, const QString &suffix, bool decode, Image &out, bool verify)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Error::Read;
    if (file.size() <= 0)
        return Error::Invalid;
    if (file.size() > maxBytes)
        return Error::TooLarge;
    const auto *data = file.map(0, file.size());
    if (!data)
        return Error::Read;
    if (suffix == u"tga")
        return readTga(data, file.size(), decode, out);
    if (suffix == u"icns")
        return readIcns(data, file.size(), decode, out, verify);
    return Error::Unsupported;
}

} // namespace

Error readIconFormat(const QString &path, const QString &suffix, bool decode, Image &out)
{
    return read(path, suffix, decode, out, false);
}

Error writeIconFormat(const QString &path, const QString &suffix, const QImage &pixels)
{
    if (suffix != u"tga" && suffix != u"icns")
        return Error::Unsupported;
    if (pixels.isNull())
        return Error::Invalid;
    if (qint64(pixels.width()) * pixels.height() > maxPixels
        || (suffix == u"tga" && (pixels.width() > 65535 || pixels.height() > 65535)))
        return Error::TooLarge;
    const auto format = pixels.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32;
    const QColorSpace srgb(QColorSpace::SRgb);
    const auto source = pixels.colorSpace().isValid() ? pixels.convertedToColorSpace(srgb, format)
                                                      : pixels.convertToFormat(format);
    if (source.isNull())
        return Error::Unsupported;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return Error::Write;
    auto cleanup = qScopeGuard([&] { file.remove(); });
    QImage expected;
    if (suffix == u"tga") {
        if (!writeTga(file, source))
            return Error::Write;
        expected = source;
        if (!expected.colorSpace().isValid())
            expected.setColorSpace(srgb);
    } else if (!writeIcns(file, source, expected)) {
        return Error::Write;
    }
    if (!file.flush() || file.error() != QFile::NoError)
        return Error::Write;
    file.close();
    Image check;
    if (read(path, suffix, true, check, true) != Error::None
        || check.pixels.convertToFormat(expected.format()) != expected)
        return Error::Verify;
    cleanup.dismiss();
    return Error::None;
}

} // namespace pro
