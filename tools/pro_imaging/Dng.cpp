// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Dng.h"

#include <QDateTime>
#include <QFile>
#include <QMap>
#include <QScopeGuard>
#include <QtEndian>

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <utility>

using namespace Qt::StringLiterals;

namespace pro {
namespace {

// DNG 1.4, classic little-endian TIFF. The only image is the unrendered CFA
// raster in IFD 0. Small tag values are inline and larger ones are word-aligned.
template <typename T> void append(QByteArray &bytes, T value)
{
    const auto stored = qToLittleEndian(value);
    bytes.append(reinterpret_cast<const char *>(&stored), sizeof(stored));
}

struct Field {
    quint16 type;
    quint32 count;
    QByteArray data;
};
using Directory = QMap<quint16, Field>;

Field bytes(QByteArray value, quint16 type = 1)
{
    return { type, quint32(value.size()), std::move(value) };
}

Field text(const QByteArray &value)
{
    return bytes(value + '\0', 2);
}

Field shorts(std::initializer_list<quint16> values)
{
    QByteArray data;
    for (const auto value : values)
        append(data, value);
    return { 3, quint32(values.size()), std::move(data) };
}

Field longs(std::initializer_list<quint32> values)
{
    QByteArray data;
    for (const auto value : values)
        append(data, value);
    return { 4, quint32(values.size()), std::move(data) };
}

void rational(QByteArray &data, double value)
{
    // All callers validate range first. Six fractional digits retain the
    // precision of LibRaw's calibration table and typical camera multipliers.
    append(data, qint32(std::round(value * 1000000.0)));
    append(data, qint32(1000000));
}

QByteArray serialize(const Directory &entries, quint32 start)
{
    QByteArray records, extra;
    const auto payload = start + 2 + quint32(entries.size()) * 12 + 4;
    append(records, quint16(entries.size()));
    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
        append(records, it.key());
        append(records, it->type);
        append(records, it->count);
        if (it->data.size() <= 4) {
            records.append(it->data.leftJustified(4, '\0'));
        } else {
            append(records, payload + quint32(extra.size()));
            extra.append(it->data);
            if (extra.size() & 1)
                extra.append('\0');
        }
    }
    append(records, quint32(0)); // No linked image directories.
    return records + extra;
}

template <size_t N> QByteArray ascii(const char (&value)[N])
{
    const auto *end = static_cast<const char *>(std::memchr(value, '\0', N));
    if (!end)
        return {};
    QByteArray result(value, end - value);
    for (const auto c : std::as_const(result))
        if (c < 32 || c > 126)
            return {};
    return result.trimmed();
}

Directory exifFields(const libraw_data_t &data)
{
    Directory exif;
    const auto &info = data.other;
    const auto exposure = [&](quint16 tag, double value) {
        if (value >= 0.000001 && value <= 2000) {
            QByteArray payload;
            rational(payload, value);
            exif[tag] = { 5, 1, payload };
        }
    };
    exposure(33434, info.shutter);
    exposure(33437, info.aperture);
    exposure(37386, info.focal_len);
    if (info.iso_speed > 0 && info.iso_speed <= 65535)
        exif[34855] = shorts({ quint16(std::round(info.iso_speed)) });
    if (info.timestamp > 0) {
        const auto time = QDateTime::fromSecsSinceEpoch(info.timestamp);
        if (time.isValid() && time.date().year() <= 9999)
            exif[36867] = text(time.toString(u"yyyy:MM:dd HH:mm:ss"_s).toLatin1());
    }
    const auto lens = ascii(data.lens.Lens);
    const auto lensMake = ascii(data.lens.LensMake);
    if (!lens.isEmpty())
        exif[42036] = text(lens);
    if (!lensMake.isEmpty())
        exif[42035] = text(lensMake);
    if (!exif.isEmpty())
        exif[36864] = bytes("0231", 7); // ExifVersion, UNDEFINED
    return exif;
}

bool colorFields(const libraw_colordata_t &color, Directory &tags)
{
    const auto &m = color.cam_xyz;
    QByteArray matrix, neutral;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            if (!std::isfinite(m[r][c]) || std::abs(m[r][c]) > 100)
                return false;
            rational(matrix, m[r][c]);
        }
        if (!(color.cam_mul[r] > 0))
            return false;
        const double ratio = double(color.cam_mul[1]) / color.cam_mul[r];
        if (!(ratio >= 0.000001 && ratio <= 100))
            return false;
        rational(neutral, ratio);
    }
    // Reject unknown cameras lacking a usable native XYZ-to-camera matrix.
    const auto det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
                     - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                     + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    if (std::abs(det) < 1e-7)
        return false;
    tags[50721] = { 10, 9, matrix }; // ColorMatrix1, signed rationals
    tags[50778] = shorts({ 21 });    // CalibrationIlluminant1, D65
    tags[50728] = { 5, 3, neutral }; // AsShotNeutral
    return true;
}

// CFA and black level patterns both start at the first pixel of ActiveArea.
// LibRaw distinguishes the two Bayer greens. Fold them only for the color
// pattern, retaining each site's individual black level.
bool mosaicFields(LibRaw &raw, Directory &tags)
{
    const auto &id = raw.imgdata.idata;
    const auto &color = raw.imgdata.color;
    const auto &black = color.cblack;
    const bool xtrans = id.filters == LIBRAW_XTRANS;
    if (id.colors != 3 || std::memcmp(id.cdesc, "RGB", 3) || (id.filters < 1000 && !xtrans)
        || !color.maximum || color.maximum > 65535)
        return false;
    const quint16 side = xtrans ? 6 : 2;
    const unsigned rows = black[4], columns = black[5];
    if ((rows == 0) != (columns == 0) || (rows && (side % rows || side % columns)))
        return false;
    if (side == 2) {
        for (int y = 2; y < 8; ++y)
            for (int x = 0; x < 2; ++x)
                if (raw.COLOR(y, x) != raw.COLOR(y % 2, x))
                    return false;
    }

    QByteArray pattern, levels;
    int counts[3]{};
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            const int index = raw.COLOR(y, x);
            if (index < 0 || index > 3 || (index == 3 && id.cdesc[3] != 'G'))
                return false;
            const int channel = index == 3 ? 1 : index;
            ++counts[channel];
            pattern.append(char(channel));
            quint64 baseline = quint64(color.black) + black[index];
            if (rows)
                baseline += black[6 + (unsigned(y) % rows) * columns + unsigned(x) % columns];
            if (baseline >= color.maximum)
                return false;
            append(levels, quint16(baseline));
        }
    }
    if (side == 2) {
        if (counts[0] != 1 || counts[1] != 2 || counts[2] != 1 || pattern[0] + pattern[3] != 2)
            return false;
    } else if (counts[0] != 8 || counts[1] != 20 || counts[2] != 8) {
        return false;
    }

    tags[33421] = shorts({ side, side });
    tags[33422] = bytes(pattern);
    tags[50710] = bytes(QByteArray("\0\1\2", 3));
    tags[50711] = shorts({ 1 });
    tags[50713] = shorts({ side, side });
    tags[50714] = { 3, quint32(side) * side, levels };
    tags[50717] = longs({ color.maximum });
    return true;
}

bool sensorFields(LibRaw &raw, Directory &tags)
{
    const auto &data = raw.imgdata;
    const auto &s = data.sizes;
    const auto &id = data.idata;
    const auto make = ascii(id.make), model = ascii(id.model);
    if (id.dng_version || id.is_foveon || id.raw_count != 1 || raw.is_fuji_rotated()
        || s.pixel_aspect != 1.0 || s.flip < 0 || s.flip > 7 || !s.width || !s.height
        || qint64(s.raw_width) * s.raw_height > maxPixels || s.left_margin + s.width > s.raw_width
        || s.top_margin + s.height > s.raw_height || make.isEmpty() || model.isEmpty())
        return false;
    if (!colorFields(data.color, tags) || !mosaicFields(raw, tags))
        return false;
    const auto name = model.toLower().startsWith(make.toLower() + ' ') ? model : make + ' ' + model;
    constexpr quint16 orientation[] = { 1, 2, 4, 3, 5, 8, 6, 7 }; // LibRaw flip flags to TIFF
    tags[254] = longs({ 0 });
    tags[256] = longs({ s.raw_width });
    tags[257] = longs({ s.raw_height });
    tags[258] = shorts({ 16 });
    tags[262] = shorts({ 32803 }); // CFA
    tags[271] = text(make);
    tags[272] = text(model);
    tags[274] = shorts({ orientation[s.flip] });
    tags[277] = shorts({ 1 });
    tags[278] = longs({ s.raw_height });
    tags[284] = shorts({ 1 });
    tags[305] = text("Engineer Pro Imaging");
    tags[50706] = bytes(QByteArray("\1\4\0\0", 4));
    tags[50707] = bytes(QByteArray("\1\1\0\0", 4));
    tags[50708] = text(name);
    // The standard camera crop is relative to the full raster in LibRaw, but
    // to ActiveArea in DNG. Incomplete or inconsistent hints do not justify
    // trimming real pixels. This metadata never changes the stored samples.
    const auto &crop = s.raw_inset_crops[0];
    if (crop.cwidth && crop.cheight && crop.cleft >= s.left_margin && crop.ctop >= s.top_margin
        && crop.cleft + crop.cwidth <= s.left_margin + s.width
        && crop.ctop + crop.cheight <= s.top_margin + s.height) {
        tags[50719] =
            longs({ quint32(crop.cleft - s.left_margin), quint32(crop.ctop - s.top_margin) });
        tags[50720] = longs({ crop.cwidth, crop.cheight });
    } else {
        tags[50719] = longs({ 0, 0 });
        tags[50720] = longs({ s.width, s.height });
    }
    tags[50829] = longs({ s.top_margin, s.left_margin, quint32(s.top_margin) + s.height,
                          quint32(s.left_margin) + s.width });
    return true;
}

} // namespace

bool supportsDng(LibRaw &raw)
{
    Directory tags;
    return sensorFields(raw, tags);
}

Error writeDng(const QString &destination, LibRaw &raw)
{
    static_assert(Q_BYTE_ORDER == Q_LITTLE_ENDIAN);
    const auto &data = raw.imgdata;
    const auto &s = data.sizes;
    const auto *samples = data.rawdata.raw_image;
    const int stride = 2 * s.raw_width;
    Directory fields;
    if (!samples || raw.error_count() || !sensorFields(raw, fields)
        || s.raw_pitch < unsigned(stride) || (s.raw_pitch & 1u)
        || s.raw_pitch > maxBytes / s.raw_height)
        return Error::Unsupported;
    QByteArray packed;
#ifdef ENGINEER_DNG_LOSSLESS
    packed = compressDng(samples, s.raw_width, s.raw_height, int(s.raw_pitch));
#endif
    if (packed.size() > maxBytes)
        return Error::TooLarge;
    fields[259] = shorts({ quint16(packed.isEmpty() ? 1 : 7) });
    fields[273] = longs({ 0 }); // StripOffsets, finalized below.
    fields[279] =
        longs({ packed.isEmpty() ? quint32(stride) * s.raw_height : quint32(packed.size()) });
    const auto exif = exifFields(data);
    if (!exif.isEmpty())
        fields[34665] = longs({ 0 });
    // Both offset fields are fixed-width TIFF LONG values; filling them in
    // never changes the already measured directory sizes.
    const auto exifOffset = quint32(8 + serialize(fields, 8).size());
    QByteArray supplemental;
    if (!exif.isEmpty()) {
        fields[34665] = longs({ exifOffset });
        supplemental = serialize(exif, exifOffset);
    }
    const auto stripOffset = exifOffset + quint32(supplemental.size());
    fields[273] = longs({ stripOffset });
    const QByteArray header =
        QByteArray("II*\0\x08\0\0\0", 8) + serialize(fields, 8) + supplemental;
    if (header.size() != stripOffset)
        return Error::Write;
    QFile file(destination);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return Error::Write;
    auto cleanup = qScopeGuard([&] { file.remove(); });
    if (file.write(header) != header.size())
        return Error::Write;
    if (!packed.isEmpty()) {
        if (file.write(packed) != packed.size())
            return Error::Write;
    } else {
        const auto *row = reinterpret_cast<const char *>(samples);
        for (int y = 0; y < s.raw_height; ++y) {
            if (file.write(row, stride) != stride)
                return Error::Write;
            row += s.raw_pitch;
        }
    }
    if (!file.flush() || file.error() != QFile::NoError)
        return Error::Write;
    cleanup.dismiss();
    return Error::None;
}

} // namespace pro
