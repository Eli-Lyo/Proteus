// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
#include "Protocol.h"
#include <QByteArray>
#include <QMap>
#include <QString>
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <brotli/encode.h>
#include <miniz.h>
#include <string>
#include <table_tags.h>
#include <woff2/decode.h>

namespace engineer::fontTool {
using namespace Qt::StringLiterals;
namespace {
constexpr quint32 tag(const char (&v)[5])
{
    return (quint32(v[0]) << 24) | (quint32(v[1]) << 16) | (quint32(v[2]) << 8) | quint32(v[3]);
}
constexpr auto Ttf = 0x00010000u, Otf = tag("OTTO"), Head = tag("head");
constexpr quint32 padded(quint32 n)
{
    return (n + 3) & ~3u;
}
void require(bool ok, Error reason = Error::Invalid)
{
    if (!ok)
        throw reason;
}
template <class T> T get(const QByteArray &b, qsizetype offset)
{
    require(offset >= 0 && offset + qsizetype(sizeof(T)) <= b.size());
    return qFromBigEndian<T>(b.constData() + offset);
}
quint32 u32(const QByteArray &b, qsizetype pos)
{
    return get<quint32>(b, pos);
}
quint16 u16(const QByteArray &b, qsizetype pos)
{
    return get<quint16>(b, pos);
}
void put(QByteArray &b, qsizetype pos, quint32 value)
{
    qToBigEndian(value, b.data() + pos);
}
void put16(QByteArray &b, qsizetype pos, quint16 value)
{
    qToBigEndian(value, b.data() + pos);
}
quint32 sum(const QByteArray &data, bool head = false)
{
    quint32 value = 0;
    qsizetype i = 0;
    for (; i + 4 <= data.size(); i += 4)
        if (!head || i != 8)
            value += qFromBigEndian<quint32>(data.constData() + i);
    for (; i < data.size(); ++i)
        value += quint32(quint8(data[i])) << (24 - (i % 4) * 8);
    return value;
}
struct Font {
    quint32 flavor = 0;
    QMap<quint32, QByteArray> tables;
    QString outline() const
    {
        return flavor == Otf ? u"otf"_s : u"ttf"_s;
    }
    QString family() const
    {
        const auto name = tables.value(tag("name"));
        auto count = u16(name, 2), base = u16(name, 4);
        require(base >= 6 + count * 12 && base <= name.size());
        QString result;
        int score = 0;
        for (int i = 0; i < count; ++i) {
            int pos = 6 + 12 * i;
            auto id = u16(name, pos + 6), length = u16(name, pos + 8), platform = u16(name, pos);
            int start = base + u16(name, pos + 10);
            require(start + length <= name.size());
            if ((id != 1 && id != 16) || length > 1024 || !length)
                continue;
            int rank = (id == 16 ? 8 : 0)
                       + (platform == 3   ? 4
                          : platform == 0 ? 3
                                          : 1)
                       + (u16(name, pos + 4) == 0x0409);
            if (rank <= score)
                continue;
            QString value;
            if ((platform == 0 || platform == 3) && !(length & 1)) {
                for (int j = 0; j < length; j += 2)
                    value += QChar(u16(name, start + j));
            } else if (platform == 1)
                value = QString::fromLatin1(name.constData() + start, length);
            value = value.simplified().left(200);
            if (value.isEmpty() || !value.isValidUtf16() || value.contains(QChar::Null))
                continue;
            result = value;
            score = rank;
        }
        return result;
    }
    void validate() const
    {
        const auto h = tables.value(Head), maxp = tables.value(tag("maxp")),
                   cmap = tables.value(tag("cmap"));
        auto glyphs = u16(maxp, 4);
        require(h.size() >= 54 && u32(h, 12) == 0x5f0f3cf5 && glyphs > 0 && u16(h, 18) >= 16
                && u16(h, 18) <= 16384);
        require(u16(cmap, 0) == 0 && u16(cmap, 2) > 0 && 4 + 8 * u16(cmap, 2) <= cmap.size());
        for (int i = 0; i < u16(cmap, 2); ++i)
            require(qint64(u32(cmap, 8 + 8 * i)) + 2 <= cmap.size());
        const int metrics = u16(tables.value(tag("hhea")), 34);
        require(metrics > 0 && metrics <= glyphs
                && tables.value(tag("hmtx")).size() >= 2 * (glyphs + metrics));
        require(tables.contains(tag("name")) && u16(tables.value(tag("name")), 0) <= 1);
        family();
        const auto cff = tables.value(tag("CFF ")), cff2 = tables.value(tag("CFF2"));
        if (flavor == Otf) {
            require(!tables.contains(tag("glyf")) && !tables.contains(tag("loca")));
            require((cff.size() >= 4 && cff[0] == 1 && cff2.isEmpty())
                        || (cff2.size() >= 5 && cff2[0] == 2 && cff.isEmpty()),
                    Error::Unsupported);
        } else {
            require(cff.isEmpty() && cff2.isEmpty() && tables.contains(tag("glyf"))
                        && tables.contains(tag("loca")),
                    Error::Unsupported);
            auto loca = tables.value(tag("loca"));
            auto length = tables.value(tag("glyf")).size();
            auto mode = u16(h, 50);
            require(mode <= 1 && loca.size() >= (glyphs + 1) * (mode ? 4 : 2));
            quint32 previous = 0;
            for (int i = 0; i <= glyphs; ++i) {
                const auto n = mode ? u32(loca, 4 * i) : 2u * u16(loca, 2 * i);
                require(n >= previous && n <= length);
                previous = n;
            }
        }
    }
    bool matches(const Font &other) const
    {
        if (flavor != other.flavor || tables.size() != other.tables.size())
            return false;
        for (auto it = tables.cbegin(); it != tables.cend(); ++it) {
            auto otherTable = other.tables.constFind(it.key());
            if (otherTable == other.tables.cend())
                return false;
            if (it.key() == Head) {
                if (it->left(8) != otherTable->left(8) || it->mid(12) != otherTable->mid(12))
                    return false;
            } else if (*it != *otherTable)
                return false;
        }
        return true;
    }
    quint32 size() const
    {
        quint32 result = 12 + 16 * quint32(tables.size());
        for (const auto &data : tables)
            result += padded(quint32(data.size()));
        return result;
    }
};

Font sfnt(const QByteArray &data, bool woff)
{
    Font f;
    f.flavor = u32(data, woff ? 4 : 0);
    require(f.flavor == Ttf || f.flavor == Otf, Error::Unsupported);
    int count = u16(data, woff ? 12 : 4);
    require(count > 0 && count <= 256, Error::Unsupported);
    const int start = woff ? 44 : 12, record = woff ? 20 : 16;
    const int base = start + count * record;
    require(data.size() >= base);
    if (woff)
        require(u16(data, 14) == 0 && u32(data, 8) == data.size());
    quint32 total = 12 + 16 * count;
    QList<QPair<quint32, quint32>> ranges;
    for (int i = 0; i < count; ++i) {
        const auto pos = start + record * i;
        const auto type = u32(data, pos), checksum = u32(data, pos + (woff ? 16 : 4));
        const auto offset = u32(data, pos + (woff ? 4 : 8)), length = u32(data, pos + 12);
        const auto stored = woff ? u32(data, pos + 8) : length;
        require(offset >= quint32(base) && !(offset & 3) && qint64(offset) + stored <= data.size()
                && stored <= length);
        require(!f.tables.contains(type));
        require(length <= MaxSfnt && total + padded(length) <= MaxSfnt, Error::TooLarge);
        total += padded(length);
        if (stored)
            ranges.append({ offset, offset + stored });
        QByteArray bytes;
        if (stored == length)
            bytes = data.mid(offset, length);
        else {
            bytes.resize(length);
            mz_ulong out = length, in = stored;
            require(mz_uncompress2(reinterpret_cast<uchar *>(bytes.data()), &out,
                                   reinterpret_cast<const uchar *>(data.constData() + offset), &in)
                        == MZ_OK
                    && out == length && in == stored);
        }
        require(sum(bytes, type == Head) == checksum);
        f.tables.insert(type, bytes);
    }
    std::sort(ranges.begin(), ranges.end());
    for (int i = 1; i < ranges.size(); ++i)
        require(ranges[i - 1].second <= ranges[i].first);
    if (woff)
        require(total == u32(data, 16));
    // Repacking changes offsets and invalidates the original digital signature.
    f.tables.remove(tag("DSIG"));
    f.validate();
    return f;
}

Font decodeFont(const QByteArray &data, const QString &suffix)
{
    const auto magic = u32(data, 0);
    if (suffix == u"woff2") {
        require(magic == tag("wOF2"), Error::Mismatch);
        require(u32(data, 4) == Ttf || u32(data, 4) == Otf, Error::Unsupported);
        require(u32(data, 8) == data.size() && data.size() >= 48 && u16(data, 12) > 0
                && u16(data, 12) <= 256);
        require(u32(data, 16) <= MaxSfnt, Error::TooLarge);
        std::string output;
        woff2::WOFF2StringOut sink(&output);
        sink.SetMaxSize(MaxSfnt);
        require(woff2::ConvertWOFF2ToTTF(reinterpret_cast<const uint8_t *>(data.constData()),
                                         size_t(data.size()), &sink));
        require(sink.Size() <= MaxSfnt && sink.Size() <= output.size());
        return sfnt(QByteArray::fromRawData(output.data(), qsizetype(sink.Size())), false);
    }
    if (suffix == u"woff") {
        require(magic == tag("wOFF"), Error::Mismatch);
        return sfnt(data, true);
    }
    require((suffix == u"ttf" && magic == Ttf) || (suffix == u"otf" && magic == Otf),
            Error::Mismatch);
    return sfnt(data, false);
}

QByteArray desktop(const Font &font)
{
    const auto count = quint16(font.tables.size());
    const auto pow2 = std::bit_floor(count);
    QByteArray data(12 + 16 * count, 0);
    put(data, 0, font.flavor);
    put16(data, 4, count);
    put16(data, 6, quint16(16 * pow2));
    put16(data, 8, quint16(std::bit_width(count) - 1));
    put16(data, 10, quint16(16 * (count - pow2)));
    qsizetype pos = 12, adjustment = 0;
    for (auto it = font.tables.cbegin(); it != font.tables.cend(); ++it) {
        auto length = quint32(it->size());
        put(data, pos, it.key());
        put(data, pos + 4, sum(*it, it.key() == Head));
        put(data, pos + 8, quint32(data.size()));
        put(data, pos + 12, length);
        if (it.key() == Head)
            adjustment = data.size() + 8;
        data += *it;
        data.append(padded(length) - length, '\0');
        pos += 16;
    }
    put(data, adjustment, 0);
    put(data, adjustment, 0xb1b0afbau - sum(data));
    return data;
}

QByteArray webHeader(const Font &font, bool modern)
{
    QByteArray data(modern ? 48 : 44, 0);
    put(data, 0, modern ? tag("wOF2") : tag("wOFF"));
    put(data, 4, font.flavor);
    put16(data, 12, quint16(font.tables.size()));
    put(data, 16, font.size());
    put(data, modern ? 24 : 20, u32(font.tables.value(Head), 4));
    return data;
}

QByteArray woff1(const Font &font)
{
    auto data = webHeader(font, false);
    data.append(font.tables.size() * 20, '\0');
    int pos = 44;
    for (auto it = font.tables.cbegin(); it != font.tables.cend(); ++it) {
        const auto length = quint32(it->size());
        mz_ulong n = mz_compressBound(length);
        QByteArray compressed(n, Qt::Uninitialized);
        require(mz_compress2(reinterpret_cast<uchar *>(compressed.data()), &n,
                             reinterpret_cast<const uchar *>(it->constData()), length, 6)
                == MZ_OK);
        if (n >= length)
            compressed = *it;
        else
            compressed.resize(n);
        const auto stored = quint32(compressed.size());
        put(data, pos, it.key());
        put(data, pos + 4, quint32(data.size()));
        put(data, pos + 8, stored);
        put(data, pos + 12, length);
        put(data, pos + 16, sum(*it, it.key() == Head));
        data += compressed;
        data.append(padded(stored) - stored, '\0');
        pos += 20;
    }
    put(data, 8, quint32(data.size()));
    return data;
}
void appendBase128(QByteArray &b, quint32 n)
{
    int shift = 0;
    while ((n >> shift) > 127)
        shift += 7;
    for (; shift >= 0; shift -= 7)
        b += char(((n >> shift) & 127) | (shift ? 128 : 0));
}
QByteArray modernWeb(const Font &font)
{
    auto data = webHeader(font, true);
    QByteArray raw;
    raw.reserve(font.size());
    for (auto it = font.tables.cbegin(); it != font.tables.cend(); ++it) {
        int index = 0;
        while (index < 63 && woff2::kKnownTags[index] != it.key())
            ++index;
        // Null transforms keep original outline bytes, hinting and variation tables.
        const auto transform = (it.key() == tag("glyf") || it.key() == tag("loca")) ? 3 : 0;
        data += char(index | (transform << 6));
        if (index == 63) {
            auto offset = data.size();
            data.append(4, '\0');
            put(data, offset, it.key());
        }
        appendBase128(data, quint32(it->size()));
        raw += *it;
    }
    size_t n = BrotliEncoderMaxCompressedSize(size_t(raw.size()));
    const auto prefix = data.size();
    require(n > 0 && n <= MaxSfnt + 1024 * 1024, Error::TooLarge);
    data.resize(prefix + qsizetype(n));
    require(BrotliEncoderCompress(6, BROTLI_DEFAULT_WINDOW, BROTLI_MODE_FONT, size_t(raw.size()),
                                  reinterpret_cast<const uint8_t *>(raw.constData()), &n,
                                  reinterpret_cast<uint8_t *>(data.data() + prefix)));
    data.resize(prefix + qsizetype(n));
    data.append((4 - data.size() % 4) % 4, '\0');
    put(data, 8, quint32(data.size()));
    put(data, 20, quint32(n));
    return data;
}
QByteArray encodeFont(const Font &source, const QString &suffix)
{
    if (suffix == source.outline())
        return desktop(source);
    require(suffix == u"woff" || suffix == u"woff2", Error::Unsupported);
    // Web containers reference the recalculated checksum of the canonical sfnt.
    auto normalized = sfnt(desktop(source), false);
    return suffix == u"woff" ? woff1(normalized) : modernWeb(normalized);
}
} // namespace
} // namespace engineer::fontTool
