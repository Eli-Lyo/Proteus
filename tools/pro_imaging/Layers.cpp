// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ProImage.h"

#include <QBuffer>
#include <QColorSpace>
#include <QDataStream>
#include <QFile>
#include <QImageReader>
#include <QScopeGuard>
#include <QSet>
#include <QXmlStreamReader>
#include <QtEndian>

#include <miniz.h>

#include <cstring>
#include <limits>

using namespace Qt::StringLiterals;

namespace pro {
namespace {

Error canvas(quint32 w, quint32 h, Image &image)
{
    if (!w || !h)
        return Error::Invalid;
    if (quint64(w) * h > quint64(maxPixels))
        return Error::TooLarge;
    image.size = QSize(int(w), int(h));
    return Error::None;
}

// Only a saved, full-resolution composite can represent the final Photoshop
// appearance. The thumbnail and the pixels of individual layers are never used.
struct Photoshop {
    QFile &file;
    QDataStream stream;
    QColorSpace profile;
    bool transparency = false;
    bool hasLayers = false;
    bool selection = false;

    explicit Photoshop(QFile &f)
        : file(f)
        , stream(&f)
    {
    }

    bool skip(qint64 bytes, qint64 limit)
    {
        return bytes >= 0 && bytes <= limit - file.pos() && file.seek(file.pos() + bytes);
    }

    Error resources(qint64 end)
    {
        int blocks = 0;
        while (file.pos() < end) {
            if (++blocks > 65536)
                return Error::TooLarge;
            if (end - file.pos() < 12 || file.read(4) != "8BIM")
                return Error::Invalid;
            quint16 id;
            quint8 name;
            quint32 size;
            stream >> id >> name;
            if (!skip(name + (name + 1) % 2, end))
                return Error::Invalid;
            stream >> size;
            const auto next = file.pos() + size + size % 2;
            if (next > end || stream.status() != QDataStream::Ok)
                return Error::Invalid;
            if (id == 1057) { // Version Info, hasRealMergedData
                if (size < 5)
                    return Error::Invalid;
                const auto version = file.read(5);
                if (version.size() != 5)
                    return Error::Invalid;
                if (version.at(4) == 0)
                    return Error::NoComposite;
            } else if (id == 1039) { // ICC profile
                if (size > 4 * 1024 * 1024)
                    return Error::TooLarge;
                profile = QColorSpace::fromIccProfile(file.read(size));
                if (!profile.isValid())
                    return Error::Unsupported;
            } else if (id == 1053 && size >= 4) { // Named alpha / selection channel
                quint32 first;
                stream >> first;
                selection = first != 0;
            }
            if (!file.seek(next))
                return Error::Read;
        }
        return Error::None;
    }

    bool layers(quint32 length, qint64 end)
    {
        if (!length)
            return true;
        if (length < 2 || length > end - file.pos())
            return false;
        qint16 count;
        stream >> count;
        hasLayers |= count != 0;
        transparency |= count < 0;
        return skip(length - 2, end);
    }

    // A negative layer count identifies the merged transparency plane.
    // High-bit-depth files may put the layer count in the Lr16 block.
    bool readLength(quint32 &length, bool wide)
    {
        if (wide) {
            quint64 size;
            stream >> size;
            if (size > quint64(maxBytes))
                return false;
            length = quint32(size);
        } else {
            stream >> length;
        }
        return stream.status() == QDataStream::Ok;
    }

    bool masks(qint64 end, bool large)
    {
        if (end == file.pos())
            return true;
        quint32 length;
        if (!readLength(length, large) || !layers(length, end))
            return false;
        if (file.pos() == end)
            return true;
        stream >> length;
        if (!skip(length, end))
            return false;
        int blocks = 0;
        while (end - file.pos() >= 12) {
            const auto signature = file.read(4);
            if (++blocks > 65536 || (signature != "8BIM" && (!large || signature != "8B64")))
                return false;
            const auto key = file.read(4);
            const bool wide =
                large
                && (key == "LMsk" || key == "Lr16" || key == "Lr32" || key == "Layr"
                    || key == "Mt16" || key == "Mt32" || key == "Mtrn" || key == "Alph"
                    || key == "FMsk" || key == "lnk2" || key == "FEid" || key == "FXid"
                    || key == "PxSD" || signature == "8B64");
            if (!readLength(length, wide))
                return false;
            const qint64 next = file.pos() + length + (4 - length % 4) % 4;
            if (next > end || stream.status() != QDataStream::Ok)
                return false;
            if ((key == "Lr16" || key == "Layr") && !layers(length, end))
                return false;
            transparency |= key == "Mtrn" || key == "Mt16";
            if (!file.seek(next))
                return false;
        }
        return skip(end - file.pos(), end);
    }
};

// PSD PackBits rows each have their own compressed byte count.
bool packBits(QByteArrayView input, QByteArray &row)
{
    qsizetype in = 0, out = 0;
    while (in < input.size()) {
        const int code = qint8(input[in++]);
        if (code == -128)
            continue;
        const int count = 1 + qAbs(code);
        if (count > row.size() - out)
            return false;
        if (code < 0) {
            if (in == input.size())
                return false;
            std::memset(row.data() + out, quint8(input[in++]), count);
        } else {
            if (count > input.size() - in)
                return false;
            std::memcpy(row.data() + out, input.data() + in, count);
            in += count;
        }
        out += count;
    }
    return out == row.size();
}

// A single stream contains the whole composite in channel-major order. Inflate
// into a scanline, never into an additional full-size planar allocation.
struct Inflater {
    mz_stream stream{};
    QByteArray chunk;
    bool ended = false;

    ~Inflater()
    {
        if (stream.state)
            mz_inflateEnd(&stream);
    }

    bool read(QFile &file, QByteArray &row, bool finish = false)
    {
        if (ended)
            return finish && !stream.avail_in && file.atEnd();
        if (!stream.state && mz_inflateInit(&stream) != MZ_OK)
            return false;
        stream.next_out = reinterpret_cast<unsigned char *>(row.data());
        stream.avail_out = finish ? 1 : unsigned(row.size());
        while (stream.avail_out) {
            if (!stream.avail_in && !file.atEnd()) {
                chunk = file.read(64 * 1024);
                if (chunk.isEmpty())
                    return false;
                stream.next_in = reinterpret_cast<const unsigned char *>(chunk.constData());
                stream.avail_in = unsigned(chunk.size());
            }
            const auto before = stream.avail_out;
            const auto status = mz_inflate(&stream, MZ_NO_FLUSH);
            if (status == MZ_STREAM_END) {
                ended = true;
                return finish ? stream.avail_out == 1 && !stream.avail_in && file.atEnd()
                              : !stream.avail_out;
            }
            if (status != MZ_OK
                || (before == stream.avail_out && (stream.avail_in || file.atEnd())))
                return false;
        }
        return !finish;
    }
};

template <typename Sample>
void putRow(QImage &image, int y, int plane, const QByteArray &row, bool gray, bool prediction)
{
    constexpr auto max = std::numeric_limits<Sample>::max();
    const bool single = gray && !image.hasAlphaChannel();
    auto *pixels = reinterpret_cast<Sample *>(image.scanLine(y));
    const auto *input = row.constData();
    Sample value = 0;
    for (int x = 0; x < image.width(); ++x) {
        const auto delta = qFromBigEndian<Sample>(input + x * sizeof(Sample));
        value = prediction ? Sample(value + delta) : delta;
        if (single) {
            pixels[x] = value;
            continue;
        }
        auto *p = pixels + x * 4;
        if (plane == 0)
            p[3] = max;
        if (gray && plane == 0)
            p[0] = p[1] = p[2] = value;
        else if (plane < (gray ? 1 : 3))
            p[plane] = value;
        else if (image.hasAlphaChannel()) {
            // Photoshop stores the merged color over a white matte. Recover
            // straight components before Qt applies the destination transform.
            p[3] = value;
            for (int c = 0; c < 3; ++c) {
                const auto color = qMax(0, int(p[c]) + int(value) - int(max));
                p[c] = value ? Sample((quint64(color) * max + value / 2) / value) : 0;
            }
        }
    }
}

// A Gray ICC profile cannot tag an RGB image. With gray+alpha, transform
// each possible source shade once, then use this lookup without touching alpha.
template <typename Sample> bool colorizeGray(QImage &image, const QColorSpace &gray)
{
    constexpr bool wide = sizeof(Sample) == 2;
    QImage ramp(256, wide ? 256 : 1, wide ? QImage::Format_Grayscale16 : QImage::Format_Grayscale8);
    if (ramp.isNull())
        return false;
    auto *p = reinterpret_cast<Sample *>(ramp.bits());
    for (int i = 0; i < ramp.width() * ramp.height(); ++i)
        p[i] = Sample(i);
    ramp.setColorSpace(gray);
    const QColorSpace srgb(QColorSpace::SRgb);
    ramp.convertToColorSpace(srgb, wide ? QImage::Format_RGBX64 : QImage::Format_RGBX8888);
    if (ramp.isNull() || ramp.depth() != int(sizeof(Sample) * 32) || ramp.colorSpace() != srgb)
        return false;
    const auto *palette = reinterpret_cast<const Sample *>(ramp.constBits());
    for (int y = 0; y < image.height(); ++y) {
        auto *row = reinterpret_cast<Sample *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x, row += 4)
            std::memcpy(row, palette + row[0] * 4, 3 * sizeof(Sample));
    }
    image.setColorSpace(srgb);
    return true;
}

Error readPsd(QFile &file, bool decode, Image &out, bool large)
{
    Photoshop psd(file);
    auto &stream = psd.stream;
    if (file.read(4) != "8BPS")
        return Error::Invalid;
    quint16 version, planes, depth, mode;
    quint32 h, w, length;
    stream >> version;
    if (version != (large ? 2 : 1))
        return Error::Unsupported;
    if (file.read(6) != QByteArray(6, 0))
        return Error::Invalid;
    stream >> planes >> h >> w >> depth >> mode;
    const bool gray = mode == 1;
    const int colors = gray ? 1 : 3;
    if ((!gray && mode != 3) || (depth != 8 && depth != 16) || planes < colors
        || planes > colors + 1)
        return Error::Unsupported;
    const auto maxSide = large ? 300000u : 30000u;
    if (w > maxSide || h > maxSide)
        return Error::TooLarge;
    if (auto e = canvas(w, h, out); e != Error::None)
        return e;
    out.bits = depth;
    stream >> length;
    if (!psd.skip(length, file.size()))
        return Error::Invalid;
    stream >> length;
    if (length > file.bytesAvailable())
        return Error::Invalid;
    if (auto e = psd.resources(file.pos() + length); e != Error::None)
        return e;
    if (!psd.readLength(length, large) || length > file.bytesAvailable()
        || !psd.masks(file.pos() + length, large) || stream.status() != QDataStream::Ok)
        return Error::Invalid;
    out.alpha = planes > colors && (psd.transparency || (!psd.hasLayers && !psd.selection));
    if (psd.profile.isValid()
        && psd.profile.colorModel()
               != (gray ? QColorSpace::ColorModel::Gray : QColorSpace::ColorModel::Rgb))
        return Error::Unsupported;
    if (file.bytesAvailable() <= 2)
        return Error::NoComposite;
    quint16 compression;
    stream >> compression;
    const auto rowCount = planes * h;
    const auto stride = int(w * depth / 8);
    QByteArray counts;
    const auto countBytes = large ? 4u : 2u;
    const auto rowLength = [&](quint32 index) {
        const auto ptr = counts.constData() + index * countBytes;
        return large ? qFromBigEndian<quint32>(ptr) : quint32(qFromBigEndian<quint16>(ptr));
    };
    if (compression == 0) {
        if (file.bytesAvailable() != qint64(rowCount) * stride)
            return Error::Invalid;
    } else if (compression == 1) {
        counts = file.read(countBytes * rowCount);
        if (counts.size() != countBytes * rowCount)
            return Error::Invalid;
        qint64 bytes = 0;
        for (quint32 i = 0; i < rowCount; ++i) {
            const auto n = rowLength(i);
            if (!n || n > maxBytes)
                return Error::Invalid;
            bytes += n;
        }
        if (bytes != file.bytesAvailable())
            return Error::Invalid;
    } else if (compression > 3)
        return Error::Unsupported;
    else if (file.bytesAvailable() < 8)
        return Error::Invalid;
    if (!decode)
        return Error::None;

    const bool single = gray && !out.alpha;
    const auto format =
        single      ? (depth == 8 ? QImage::Format_Grayscale8 : QImage::Format_Grayscale16)
        : out.alpha ? (depth == 8 ? QImage::Format_RGBA8888 : QImage::Format_RGBA64)
                    : (depth == 8 ? QImage::Format_RGBX8888 : QImage::Format_RGBX64);
    QImage image(out.size, format);
    if (image.isNull())
        return Error::TooLarge;
    QByteArray row(stride, Qt::Uninitialized);
    Inflater zip;
    for (quint32 i = 0; i < rowCount; ++i) {
        if (compression == 0) {
            if (file.read(row.data(), stride) != stride)
                return Error::Read;
        } else if (compression == 1) {
            const auto lengthHere = rowLength(i);
            const auto compressed = file.read(lengthHere);
            if (compressed.size() != lengthHere || !packBits(compressed, row))
                return Error::Invalid;
        } else if (!zip.read(file, row))
            return Error::Invalid;

        if (!out.alpha && i / h >= quint32(colors))
            continue;
        if (depth == 8)
            putRow<quint8>(image, int(i % h), int(i / h), row, gray, compression == 3);
        else
            putRow<quint16>(image, int(i % h), int(i / h), row, gray, compression == 3);
    }
    if (compression >= 2 && !zip.read(file, row, true))
        return Error::Invalid;
    if (gray && out.alpha && psd.profile.isValid()) {
        if (!(depth == 8 ? colorizeGray<quint8>(image, psd.profile)
                         : colorizeGray<quint16>(image, psd.profile)))
            return Error::Unsupported;
    } else if (psd.profile.isValid())
        image.setColorSpace(psd.profile);
    else if (!single)
        image.setColorSpace(QColorSpace::SRgb);
    out.pixels = std::move(image);
    return Error::None;
}

// ZIP projects are read in memory. No archive pathname is ever used for I/O.
size_t readAt(void *opaque, mz_uint64 offset, void *data, size_t n)
{
    auto &file = *static_cast<QFile *>(opaque);
    if (offset > mz_uint64(file.size()) || n > mz_uint64(file.size()) - offset
        || !file.seek(qint64(offset)))
        return 0;
    return size_t(qMax<qint64>(0, file.read(static_cast<char *>(data), qint64(n))));
}

Error documentSize(const QByteArray &data, bool kra, Image &out)
{
    QXmlStreamReader xml(data);
    xml.setEntityExpansionLimit(1);
    int depth = 0, elements = 0;
    bool found = false;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::EntityReference)
            return Error::Unsupported;
        // Krita normally writes a public DOC doctype. Do not resolve external
        // references or process declarations from an internal DTD subset.
        if (token == QXmlStreamReader::DTD && xml.text().contains(u'['))
            return Error::Unsupported;
        if (token == QXmlStreamReader::EndElement)
            --depth;
        if (token != QXmlStreamReader::StartElement)
            continue;
        if (++depth > 256 || ++elements > 100000)
            return Error::TooLarge;
        const auto attrs = xml.attributes();
        if (depth == 1 && xml.name() != (kra ? u"DOC"_s : u"image"_s))
            return Error::Invalid;
        if (kra && attrs.hasAttribute(u"keyframes"_s))
            return Error::Unsupported;
        if (kra ? depth == 2 && xml.name() == u"IMAGE" : depth == 1) {
            if (found)
                return Error::Unsupported;
            found = true;
            const auto w = attrs.value(kra ? u"width"_s : u"w"_s).toUInt();
            const auto h = attrs.value(kra ? u"height"_s : u"h"_s).toUInt();
            if (const auto e = canvas(w, h, out); e != Error::None)
                return e;
        }
    }
    return xml.hasError() || !found ? Error::Invalid : Error::None;
}

Error compositePng(QByteArray &png, bool decode, Image &out)
{
    if (png.size() < 45 || !png.startsWith("\x89PNG\r\n\x1a\n"))
        return Error::Invalid;
    const char *p = png.constData();
    const auto bits = quint8(p[24]);
    const auto type = quint8(p[25]);
    if ((bits != 8 && bits != 16) || (type != 0 && type != 2 && type != 4 && type != 6))
        return Error::Unsupported;
    out.bits = bits;
    out.alpha = type == 4 || type == 6;
    bool imageData = false, end = false;
    for (qsizetype pos = 8; pos <= png.size() - 12;) {
        const auto n = qFromBigEndian<quint32>(p + pos);
        const QByteArrayView name(p + pos + 4, 4);
        if (n > png.size() - pos - 12 || (pos == 8 && (name != "IHDR" || n != 13))
            || (pos != 8 && name == "IHDR"))
            return Error::Invalid;
        if (name == "acTL")
            return Error::Unsupported;
        out.alpha |= name == "tRNS";
        imageData |= name == "IDAT" && n > 0;
        pos += n + 12;
        if (name == "IEND") {
            end = !n && pos == png.size();
            break;
        }
    }
    if (!end || !imageData)
        return Error::Invalid;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::ReadOnly))
        return Error::Read;
    QImageReader reader(&buffer, "png");
    reader.setAutoDetectImageFormat(false);
    if (!reader.canRead() || reader.size() != out.size)
        return Error::Invalid;
    if (decode) {
        if (!reader.read(&out.pixels) || out.pixels.size() != out.size)
            return Error::Invalid;
        if (bits == 16 && out.pixels.depth() < 48
            && out.pixels.format() != QImage::Format_Grayscale16)
            return Error::Unsupported;
    }
    return Error::None;
}

Error readDrawing(QFile &file, bool kra, bool decode, Image &out)
{
    if (file.peek(4) != "PK\003\004" || !file.seek(qMax<qint64>(0, file.size() - 65557)))
        return Error::Invalid;
    const auto tail = file.read(65557);
    const auto eocd = tail.lastIndexOf("PK\005\006");
    if (eocd < 0 || tail.size() - eocd < 22)
        return Error::Invalid;
    const auto *dir = tail.constData() + eocd;
    const auto count = qFromLittleEndian<quint16>(dir + 10);
    const auto dirSize = qFromLittleEndian<quint32>(dir + 12);
    if (qFromLittleEndian<quint32>(dir + 4) || qFromLittleEndian<quint16>(dir + 8) != count
        || tail.size() - eocd != 22 + qFromLittleEndian<quint16>(dir + 20))
        return Error::Invalid;
    if (count > 16384 || dirSize > 8 * 1024 * 1024)
        return Error::TooLarge;
    if (quint64(qFromLittleEndian<quint32>(dir + 16)) + dirSize
        != quint64(file.size() - tail.size() + eocd))
        return Error::Invalid;

    mz_zip_archive zip{};
    zip.m_pRead = readAt;
    zip.m_pIO_opaque = &file;
    if (!mz_zip_reader_init(&zip, mz_uint64(file.size()),
                            MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY))
        return Error::Invalid;
    const auto cleanup = qScopeGuard([&] { mz_zip_reader_end(&zip); });
    if (mz_zip_reader_get_num_files(&zip) != count)
        return Error::Invalid;
    QSet<QByteArray> names;
    mz_uint64 total = 0;
    QByteArray mime, xml;
    mz_uint merged = count;
    mz_uint64 mergedBytes = 0;
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat entry{};
        if (!mz_zip_reader_file_stat(&zip, i, &entry))
            return Error::Invalid;
        if (entry.m_is_encrypted || !entry.m_is_supported)
            return Error::Unsupported;
        const auto n = entry.m_uncomp_size;
        if (n > mz_uint64(maxBytes) || (total += n) > mz_uint64(maxBytes) * 8)
            return Error::TooLarge;
        const QByteArray name(entry.m_filename);
        if (name.isEmpty()
            || mz_zip_reader_get_filename(&zip, i, nullptr, 0) != mz_uint(name.size() + 1)
            || name.startsWith('/') || name.contains('\\') || name.contains(':')
            || name.split('/').contains("..") || names.contains(name))
            return Error::Invalid;
        names.insert(name);
        if (kra && name.endsWith(".keyframes.xml"))
            return Error::Unsupported;
        const bool type = name == "mimetype";
        if (!type && name != (kra ? "maindoc.xml" : "stack.xml") && name != "mergedimage.png")
            continue;
        if (!mz_zip_validate_file(&zip, i, MZ_ZIP_FLAG_VALIDATE_HEADERS_ONLY))
            return Error::Invalid;
        if (name == "mergedimage.png") {
            merged = i;
            mergedBytes = n;
            continue;
        }
        if (n > (type ? 128 : 8 * 1024 * 1024))
            return Error::TooLarge;
        auto &data = type ? mime : xml;
        data.resize(qsizetype(n));
        if (!n || !mz_zip_reader_extract_to_mem(&zip, i, data.data(), size_t(n), 0))
            return Error::Invalid;
    }
    if (mime.trimmed() != (kra ? "application/x-krita" : "image/openraster"))
        return Error::Invalid;
    if (const auto e = documentSize(xml, kra, out); e != Error::None)
        return e;
    if (merged == count || !mergedBytes)
        return Error::NoComposite;
    const auto area = quint64(out.size.width()) * out.size.height();
    if (mergedBytes > area * 10 + 16 * 1024 * 1024)
        return Error::TooLarge;
    QByteArray png(qsizetype(mergedBytes), Qt::Uninitialized);
    if (!mz_zip_reader_extract_to_mem(&zip, merged, png.data(), size_t(mergedBytes), 0))
        return Error::Invalid;
    return compositePng(png, decode, out);
}

} // namespace

Error readLayers(const QString &path, const QString &suffix, bool decode, Image &out)
{
    out = {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Error::Read;
    if (file.size() > maxBytes)
        return Error::TooLarge;
    if (suffix == u"psd" || suffix == u"psb")
        return readPsd(file, decode, out, suffix == u"psb");
    if (suffix == u"kra" || suffix == u"ora")
        return readDrawing(file, suffix == u"kra", decode, out);
    return Error::Unsupported;
}

} // namespace pro
